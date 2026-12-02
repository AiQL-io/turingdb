#include "IndexesLoader.h"

#include <stdint.h>

#include "FilePageReader.h"
#include "GraphDumpHelper.h"
#include "LoadUtils.h"

using namespace db;

IndexesLoader::IndexesLoader(fs::FilePageReader& reader)
    : _reader(reader)
{
}

IndexesLoader::~IndexesLoader() {
}

DumpResult<void> IndexesLoader::load(std::vector<IndexDeclaration>& declarations) {
    _reader.nextPage();

    if (_reader.errorOccured()) {
        return DumpError::result(DumpErrorType::COULD_NOT_READ_INDEXES, _reader.error().value());
    }

    auto it = _reader.begin();
    LoadUtils::ensureIteratorReadPage(it);

    if (auto res = GraphDumpHelper::checkFileHeader(it); !res) {
        return res.get_unexpected();
    }

    LoadUtils::ensureLoadSpace(sizeof(uint64_t), _reader, it);
    const uint64_t indexCount = it.get<uint64_t>();

    declarations.reserve(indexCount);

    for (uint64_t index = 0; index < indexCount; index++) {
        LoadUtils::ensureLoadSpace(sizeof(uint64_t), _reader, it);
        const uint64_t nameSize = it.get<uint64_t>();

        const size_t restSize = nameSize + sizeof(uint16_t) + 2 * sizeof(uint8_t);
        if (it.remainingBytes() < restSize) {
            return DumpError::result(DumpErrorType::COULD_NOT_READ_INDEXES);
        }

        const std::string_view name = it.get<char>(nameSize);
        const uint16_t property = it.get<uint16_t>();
        const uint8_t valueType = it.get<uint8_t>();
        const uint8_t isNodeIndex = it.get<uint8_t>();

        if (valueType >= static_cast<uint8_t>(ValueType::_SIZE)) {
            return DumpError::result(DumpErrorType::COULD_NOT_READ_INDEXES);
        }

        IndexDeclaration& declaration = declarations.emplace_back();
        declaration._name = std::string {name};
        declaration._property = PropertyType {PropertyTypeID {property}, static_cast<ValueType>(valueType)};
        declaration._isNodeIndex = isNodeIndex != 0;
    }

    return {};
}
