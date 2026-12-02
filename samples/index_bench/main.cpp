#include <stdint.h>
#include <stdlib.h>
#include <algorithm>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <argparse.hpp>

#include "Graph.h"
#include "JobSystem.h"
#include "Path.h"
#include "columns/ColumnIDs.h"
#include "dump/GraphDumper.h"
#include "dump/GraphLoader.h"
#include "iterators/ScanNodesByPropertyValueIterator.h"
#include "metadata/LabelSet.h"
#include "metadata/LabelSetHandle.h"
#include "metadata/PropertyType.h"
#include "versioning/Change.h"
#include "versioning/ChangeAccessor.h"
#include "versioning/CommitBuilder.h"
#include "versioning/Transaction.h"
#include "views/GraphView.h"
#include "writers/GraphWriter.h"

#include "TuringTime.h"

using namespace db;

namespace {

constexpr std::string_view ENTITY_LABEL = "__Entity__";
constexpr size_t TYPE_COUNT = 50;
constexpr size_t SUPPLIER_COUNT = 1000;
constexpr size_t ACME_COUNT = 10;

// The domain type of node i: the first SUPPLIER_COUNT nodes are suppliers, the rest spread over the other types.
std::string typeOf(size_t node) {
    if (node < SUPPLIER_COUNT) {
        return "Supplier";
    }
    return "Type" + std::to_string(node % TYPE_COUNT);
}

// The name of node i: ACME_COUNT of the suppliers are called Acme, every other node has a name of its own.
std::string nameOf(size_t node) {
    if (node < ACME_COUNT) {
        return "Acme";
    }
    return "Entity" + std::to_string(node);
}

// Writes the nodes in parts of partSize, one submitted change each, as batched ingestion does.
void writeGraph(Graph* graph, JobSystem& jobSystem, size_t nodeCount, size_t partSize) {
    for (size_t first = 0; first < nodeCount; first += partSize) {
        GraphWriter writer(graph, &jobSystem);
        const size_t last = std::min(nodeCount, first + partSize);

        for (size_t node = first; node < last; node++) {
            const NodeID id = writer.addNode({ENTITY_LABEL});
            const std::string type = typeOf(node);
            const std::string name = nameOf(node);
            writer.addNodeProperty<types::String>(id, "label", std::string_view {type});
            writer.addNodeProperty<types::String>(id, "name", std::string_view {name});
        }

        writer.submit();
    }
}

// Declares an index on the nodes' property in a change of its own.
void createIndex(Graph* graph, JobSystem& jobSystem, std::string_view indexName, std::string_view propertyName) {
    std::unique_ptr<Change> change = graph->newChange();
    ChangeAccessor access = change->access();
    CommitBuilder* tip = access.getTip();

    const std::optional<PropertyType> property = tip->viewGraph().metadata().propTypes().get(propertyName);
    tip->writeBuffer().addPendingIndex(tip->newPropertyIndex(indexName, *property, true));

    if (!access.submit(jobSystem)) {
        std::cerr << "Could not create index " << indexName << "\n";
    }
}

// Times the scan of the __Entity__ nodes whose property equals the value in microseconds, best of the iterations.
double timeScan(const GraphView& view, std::string_view propertyName, std::string_view value, int iterations, size_t& matchCount) {
    const std::optional<PropertyType> property = view.metadata().propTypes().get(propertyName);
    const std::optional<LabelID> label = view.metadata().labels().get(ENTITY_LABEL);

    LabelSet labelset;
    labelset.set(*label);
    const LabelSetHandle handle {labelset};

    double best = 0.0;
    for (int iteration = 0; iteration < iterations; iteration++) {
        ColumnNodeIDs chunk;
        size_t matches = 0;

        const TimePoint start = Clock::now();
        ScanNodesByPropertyValueChunkWriter<types::String> scan(view, property->_id, value, handle);
        scan.setNodeIDs(&chunk);
        while (scan.isValid()) {
            scan.fill(4096);
            matches += chunk.size();
        }
        const TimePoint end = Clock::now();

        const double elapsed = duration<Microseconds>(start, end);
        best = iteration == 0 ? elapsed : std::min(best, elapsed);
        matchCount = matches;
    }

    return best;
}

// The bytes of every file under the directory.
uint64_t directorySize(const std::filesystem::path& directory) {
    uint64_t bytes = 0;
    for (const std::filesystem::directory_entry& entry : std::filesystem::recursive_directory_iterator(directory)) {
        if (entry.is_regular_file()) {
            bytes += entry.file_size();
        }
    }
    return bytes;
}

// Dumps the graph, then loads it back with its index segments rebuilt, and reports the sizes and load time.
void measureDumpAndLoad(Graph* graph, const std::filesystem::path& dumpDir, int iterations) {
    std::filesystem::remove_all(dumpDir);

    if (!GraphDumper::dump(graph, fs::Path {dumpDir.string()})) {
        std::cerr << "Could not dump the graph\n";
        return;
    }

    const std::filesystem::path partsDir = dumpDir / "dataparts";
    size_t partCount = 0;
    if (std::filesystem::exists(partsDir)) {
        for (const std::filesystem::directory_entry& entry : std::filesystem::directory_iterator(partsDir)) {
            partCount += entry.is_directory();
        }
    }

    double bestLoad = 0.0;
    size_t segments = 0;
    for (int iteration = 0; iteration < iterations; iteration++) {
        std::unique_ptr<Graph> loaded = Graph::create();

        const TimePoint start = Clock::now();
        const auto loadResult = GraphLoader::load(loaded.get(), fs::Path {dumpDir.string()});
        const TimePoint end = Clock::now();

        if (!loadResult) {
            std::cerr << "Could not load the graph: " << loadResult.error().fmtMessage() << "\n";
            return;
        }

        const double elapsed = duration<Milliseconds>(start, end);
        bestLoad = iteration == 0 ? elapsed : std::min(bestLoad, elapsed);
        segments = loaded->openTransaction().viewGraph().history().indexSegments().size();
    }

    const uint64_t bytes = directorySize(dumpDir);
    std::cout << "  dump: " << bytes / 1024 << " KiB in " << partCount << " parts"
              << " (" << (partCount ? bytes / partCount / 1024 : 0) << " KiB per part)"
              << ", load with " << segments << " segments rebuilt: " << bestLoad << " ms\n";
}

}

int main(int argc, char** argv) {
    argparse::ArgumentParser parser("index_bench");
    parser.add_description("Benchmark MATCH (n:__Entity__) WHERE n.label = 'Supplier' AND n.name = 'Acme' with and without property indexes");

    size_t largestNodeCount = 0;
    size_t partSize = 0;
    int iterations = 0;
    std::string dumpDir;

    parser.add_argument("-nodes")
        .help("the largest graph; it is also run at a half and a quarter of that size")
        .default_value(size_t {400000})
        .scan<'u', size_t>()
        .store_into(largestNodeCount);
    parser.add_argument("-part")
        .default_value(size_t {50000})
        .scan<'u', size_t>()
        .store_into(partSize);
    parser.add_argument("-iters")
        .default_value(5)
        .scan<'i', int>()
        .store_into(iterations);
    parser.add_argument("-dump")
        .default_value(std::string {"index_bench_dump"})
        .store_into(dumpDir);

    try {
        parser.parse_args(argc, argv);
    } catch (const std::exception& error) {
        std::cerr << error.what() << "\n" << parser;
        return EXIT_FAILURE;
    }

    JobSystem jobSystem;
    jobSystem.init();

    std::cout << std::fixed << std::setprecision(3);

    const std::vector<size_t> nodeCounts {largestNodeCount / 4, largestNodeCount / 2, largestNodeCount};
    for (const size_t nodeCount : nodeCounts) {
        std::unique_ptr<Graph> graph = Graph::create();
        writeGraph(graph.get(), jobSystem, nodeCount, partSize);

        size_t matches = 0;
        std::cout << nodeCount << " nodes, " << SUPPLIER_COUNT << " suppliers, " << ACME_COUNT << " called Acme\n";

        const GraphView unindexed = graph->openTransaction().viewGraph();
        const double labelScan = timeScan(unindexed, "label", "Supplier", iterations, matches);
        std::cout << "  label = 'Supplier', no index:   " << labelScan << " us, " << matches << " rows\n";
        const double nameScan = timeScan(unindexed, "name", "Acme", iterations, matches);
        std::cout << "  name = 'Acme', no index:        " << nameScan << " us, " << matches << " rows\n";

        createIndex(graph.get(), jobSystem, "entityLabel", "label");
        const GraphView labelIndexed = graph->openTransaction().viewGraph();
        const double labelLookup = timeScan(labelIndexed, "label", "Supplier", iterations, matches);
        std::cout << "  label = 'Supplier', indexed:    " << labelLookup << " us, " << matches << " rows\n";

        createIndex(graph.get(), jobSystem, "entityName", "name");
        const GraphView nameIndexed = graph->openTransaction().viewGraph();
        const double nameLookup = timeScan(nameIndexed, "name", "Acme", iterations, matches);
        std::cout << "  name = 'Acme', indexed:         " << nameLookup << " us, " << matches << " rows\n";

        measureDumpAndLoad(graph.get(), std::filesystem::path {dumpDir}, iterations);
    }

    std::filesystem::remove_all(dumpDir);

    return EXIT_SUCCESS;
}
