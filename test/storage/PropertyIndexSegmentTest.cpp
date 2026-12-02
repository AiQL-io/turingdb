#include "TuringTest.h"

#include <stdint.h>

#include <algorithm>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "Graph.h"
#include "JobSystem.h"
#include "Path.h"
#include "TuringException.h"
#include "columns/ColumnIDs.h"
#include "datapart/DataPart.h"
#include "dump/GraphDumper.h"
#include "dump/GraphLoader.h"
#include "indexes/Index.h"
#include "indexes/PropertyIndexSegment.h"
#include "iterators/ScanNodesByPropertyValueIterator.h"
#include "metadata/PropertyType.h"
#include "versioning/Change.h"
#include "versioning/ChangeAccessor.h"
#include "versioning/CommitBuilder.h"
#include "versioning/CommitHistory.h"
#include "versioning/Transaction.h"
#include "views/GraphView.h"
#include "writers/GraphWriter.h"

using namespace db;
using namespace turing::test;

namespace {

constexpr size_t NODES_PER_PART = 1000;
constexpr size_t DISTINCT_NAMES = 100;

std::string nameOf(size_t node) {
    return "name" + std::to_string(node % DISTINCT_NAMES);
}

}

class PropertyIndexSegmentTest : public TuringTest {
protected:
    void initialize() override {
        _jobSystem.init();
        _graph = Graph::create("indexgraph", fs::Path {_outDir} / "original");
    }

    void addPart(size_t firstNode) {
        GraphWriter writer(_graph.get(), &_jobSystem);

        for (size_t node = firstNode; node < firstNode + NODES_PER_PART; node++) {
            const NodeID id = writer.addNode({"Entity"});
            const std::string name = nameOf(node);
            writer.addNodeProperty<types::String>(id, "name", std::string_view {name});
        }

        ASSERT_TRUE(writer.submit());
    }

    void declareIndex(Graph* graph) {
        std::unique_ptr<Change> change = graph->newChange();
        ChangeAccessor access = change->access();
        CommitBuilder* tip = access.getTip();

        const std::optional<PropertyType> name = tip->viewGraph().metadata().propTypes().get("name");
        ASSERT_TRUE(name.has_value());

        tip->writeBuffer().addPendingIndex(tip->newPropertyIndex("byName", *name, true));
        ASSERT_TRUE(access.submit(_jobSystem));
    }

    static void scanName(const GraphView& view, std::string_view name, std::vector<NodeID>& nodes) {
        const std::optional<PropertyType> property = view.metadata().propTypes().get("name");
        ASSERT_TRUE(property.has_value());

        ColumnNodeIDs chunk;
        ScanNodesByPropertyValueChunkWriter<types::String> scan(view, property->_id, name);
        scan.setNodeIDs(&chunk);

        while (scan.isValid()) {
            scan.fill(64);
            const std::vector<NodeID>& filled = chunk.getRaw();
            nodes.insert(nodes.end(), filled.begin(), filled.end());
        }

        std::ranges::sort(nodes);
    }

    static size_t segmentCount(const GraphView& view) {
        return view.history().indexSegments().size();
    }

    JobSystem _jobSystem;
    std::unique_ptr<Graph> _graph;
};

TEST_F(PropertyIndexSegmentTest, anIndexCoversEveryPart) {
    addPart(0);
    addPart(NODES_PER_PART);

    std::vector<NodeID> scanned;
    scanName(_graph->openTransaction().viewGraph(), "name7", scanned);
    EXPECT_EQ(scanned.size(), 2 * NODES_PER_PART / DISTINCT_NAMES);

    declareIndex(_graph.get());

    const GraphView view = _graph->openTransaction().viewGraph();
    EXPECT_EQ(view.indexes().size(), 1u);
    EXPECT_EQ(segmentCount(view), view.dataparts().size());

    const std::optional<PropertyType> name = view.metadata().propTypes().get("name");
    ASSERT_TRUE(name.has_value());
    for (const WeakArc<DataPart>& part : view.dataparts()) {
        EXPECT_NE(view.findNodeIndexSegment(part.get(), name->_id), nullptr);
    }

    std::vector<NodeID> indexed;
    scanName(view, "name7", indexed);
    EXPECT_EQ(indexed, scanned);
}

TEST_F(PropertyIndexSegmentTest, aPartWrittenAfterTheIndexGetsItsOwnSegment) {
    addPart(0);
    declareIndex(_graph.get());
    addPart(NODES_PER_PART);

    const GraphView view = _graph->openTransaction().viewGraph();
    EXPECT_EQ(view.indexes().size(), 1u);
    EXPECT_EQ(segmentCount(view), view.dataparts().size());

    std::vector<NodeID> nodes;
    scanName(view, "name7", nodes);
    EXPECT_EQ(nodes.size(), 2 * NODES_PER_PART / DISTINCT_NAMES);
}

TEST_F(PropertyIndexSegmentTest, segmentsListTheRowsOfAValueInRowOrder) {
    addPart(0);
    declareIndex(_graph.get());

    const GraphView view = _graph->openTransaction().viewGraph();
    ASSERT_EQ(segmentCount(view), 1u);

    const PropertyIndexSegment* segment = view.history().indexSegments().front().get();
    const TypedPropertyIndexSegment<types::String>* strings = static_cast<const TypedPropertyIndexSegment<types::String>*>(segment);

    const std::span<const uint32_t> rows = strings->getEqualRows("name42");
    EXPECT_EQ(rows.size(), NODES_PER_PART / DISTINCT_NAMES);
    EXPECT_TRUE(std::ranges::is_sorted(rows));

    EXPECT_TRUE(strings->getEqualRows("name").empty());
    EXPECT_TRUE(strings->getEqualRows("name420").empty());

    // name4 and name40 to name49
    EXPECT_EQ(strings->getPrefixRows("name4").size(), 11 * NODES_PER_PART / DISTINCT_NAMES);
    EXPECT_EQ(strings->getPrefixRows("").size(), NODES_PER_PART);
    EXPECT_TRUE(strings->getPrefixRows("zzz").empty());
}

TEST_F(PropertyIndexSegmentTest, compactionKeepsTheIndex) {
    addPart(0);
    addPart(NODES_PER_PART);
    declareIndex(_graph.get());

    ASSERT_TRUE(_graph->mergeDataParts(_jobSystem));

    const GraphView view = _graph->openTransaction().viewGraph();
    EXPECT_EQ(view.dataparts().size(), 1u);
    EXPECT_EQ(view.indexes().size(), 1u);
    EXPECT_EQ(segmentCount(view), 1u);

    std::vector<NodeID> nodes;
    scanName(view, "name7", nodes);
    EXPECT_EQ(nodes.size(), 2 * NODES_PER_PART / DISTINCT_NAMES);
}

TEST_F(PropertyIndexSegmentTest, aLoadedGraphRebuildsItsSegments) {
    addPart(0);
    declareIndex(_graph.get());
    addPart(NODES_PER_PART);

    const fs::Path dumpPath = fs::Path {_outDir} / "dump";
    const auto dumped = GraphDumper::dump(_graph.get(), dumpPath);
    ASSERT_TRUE(dumped) << dumped.error().fmtMessage();

    std::unique_ptr<Graph> loaded = Graph::create();
    const auto loadedResult = GraphLoader::load(loaded.get(), dumpPath);
    ASSERT_TRUE(loadedResult) << loadedResult.error().fmtMessage();

    const GraphView view = loaded->openTransaction().viewGraph();
    ASSERT_EQ(view.indexes().size(), 1u);
    EXPECT_EQ(view.indexes().front()->name(), "byName");
    EXPECT_EQ(segmentCount(view), view.dataparts().size());

    std::vector<NodeID> nodes;
    scanName(view, "name7", nodes);
    EXPECT_EQ(nodes.size(), 2 * NODES_PER_PART / DISTINCT_NAMES);
}

TEST_F(PropertyIndexSegmentTest, aPropertyOfAnotherTypeIsNotIndexable) {
    EXPECT_TRUE(Index::isIndexable(ValueType::String));
    EXPECT_TRUE(Index::isIndexable(ValueType::Int64));
    EXPECT_FALSE(Index::isIndexable(ValueType::List));
    EXPECT_FALSE(Index::isIndexable(ValueType::Embedding));
}
