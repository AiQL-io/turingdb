#include "IndexManager.h"

#include <algorithm>

#include "datapart/DataPart.h"
#include "versioning/CommitHistory.h"

#include "BioAssert.h"

using namespace db;

namespace {

bool segmentServes(const PropertyIndexSegment& segment, const Index& index) {
    return segment.getProperty() == index.property() && segment.isNodeSegment() == index.isNodeIndex();
}

}

IndexManager::IndexManager()
    : _indexes(std::make_unique<ArcManager<Index>>()),
    _segments(std::make_unique<ArcManager<PropertyIndexSegment>>())
{
}

IndexManager::~IndexManager() {
}

void IndexManager::clear() {
    _loadedIndexes.clear();
    _segments.reset();
    _indexes.reset();
}

WeakArc<Index> IndexManager::createIndex(std::string_view indexName, PropertyType property, bool isNodeIndex) {
    bioassert(_indexes, "Null index manager.");
    return _indexes->create(indexName, property, isNodeIndex);
}

WeakArc<Index> IndexManager::loadIndex(std::string_view indexName, PropertyType property, bool isNodeIndex) {
    const auto matches = [&](const WeakArc<Index>& index) {
        return index->name() == indexName
            && index->property() == property._id
            && index->valueType() == property._valueType
            && index->isNodeIndex() == isNodeIndex;
    };

    const auto foundIt = std::ranges::find_if(_loadedIndexes, matches);
    if (foundIt != _loadedIndexes.end()) {
        return *foundIt;
    }

    const WeakArc<Index> index = createIndex(indexName, property, isNodeIndex);
    _loadedIndexes.push_back(index);

    return index;
}

void IndexManager::indexDataParts(CommitHistory& history) {
    const std::span<const WeakArc<Index>> indexes = history.validIndexes();
    const DataPartSpan parts = history.allDataparts();
    std::vector<WeakArc<PropertyIndexSegment>>& segments = history._indexSegments;

    const auto isStale = [&](const WeakArc<PropertyIndexSegment>& segment) {
        const DataPart* part = segment->getPart();
        const auto holdsPart = [part](const WeakArc<DataPart>& candidate) {
            return candidate.get() == part;
        };
        const auto isServed = [&segment](const WeakArc<Index>& index) {
            return segmentServes(*segment, *index);
        };

        const bool partGone = std::ranges::none_of(parts, holdsPart);
        const bool indexGone = std::ranges::none_of(indexes, isServed);
        return partGone || indexGone;
    };

    std::erase_if(segments, isStale);

    for (const WeakArc<Index>& index : indexes) {
        for (const WeakArc<DataPart>& part : parts) {
            const auto coversPart = [&](const WeakArc<PropertyIndexSegment>& segment) {
                return segment->getPart() == part.get() && segmentServes(*segment, *index);
            };

            if (std::ranges::any_of(segments, coversPart)) {
                continue;
            }

            PropertyIndexSegment* built = PropertyIndexSegment::build(part, *index);
            if (built) {
                segments.push_back(_segments->takeOwnership(built));
            }
        }
    }
}
