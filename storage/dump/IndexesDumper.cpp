#include "IndexesDumper.h"

#include <stdint.h>

#include "FilePageWriter.h"
#include "GraphDumpHelper.h"

#include "dump/DumpUtils.h"
#include "indexes/Index.h"

using namespace db;

IndexesDumper::IndexesDumper(fs::FilePageWriter& writer)
    : _writer(writer)
{
}

IndexesDumper::~IndexesDumper() {
}

DumpResult<void> IndexesDumper::dump(std::span<const WeakArc<Index>> indexes) {
    GraphDumpHelper::writeFileHeader(_writer);

    const uint64_t indexCount = indexes.size();
    DumpUtils::ensureDumpSpace(sizeof(indexCount), _writer);
    _writer.writeToCurrentPage(indexCount);

    for (const WeakArc<Index>& index : indexes) {
        const std::string_view name = index->name();
        const uint64_t nameSize = name.size();
        const uint16_t property = index->property().getValue();
        const uint8_t valueType = static_cast<uint8_t>(index->valueType());
        const uint8_t isNodeIndex = index->isNodeIndex() ? 1 : 0;

        const size_t entrySize = sizeof(nameSize) + nameSize + sizeof(property) + sizeof(valueType) + sizeof(isNodeIndex);
        DumpUtils::ensureDumpSpace(entrySize, _writer);

        _writer.writeToCurrentPage(nameSize);
        _writer.writeToCurrentPage(name);
        _writer.writeToCurrentPage(property);
        _writer.writeToCurrentPage(valueType);
        _writer.writeToCurrentPage(isNodeIndex);
    }

    _writer.finish();

    if (_writer.errorOccured()) {
        return DumpError::result(DumpErrorType::COULD_NOT_WRITE_INDEXES, _writer.error().value());
    }

    return {};
}
