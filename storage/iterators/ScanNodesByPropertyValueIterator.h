#pragma once

#include <stdint.h>
#include <span>
#include <vector>

#include "Iterator.h"

#include "ChunkWriter.h"
#include "TombstoneFilter.h"
#include "columns/ColumnIDs.h"
#include "indexers/PropertyIndexer.h"
#include "metadata/LabelSetHandle.h"
#include "metadata/PropertyType.h"
#include "metadata/SupportedType.h"
#include "PropertyValueMatch.h"

namespace db {

class DataPart;

template <SupportedType T>
class TypedPropertyContainer;

template <SupportedType T>
class TypedPropertyIndexSegment;

template <SupportedType T>
class ScanNodesByPropertyValueChunkWriter : public Iterator {
public:
    using Primitive = T::Primitive;

    ScanNodesByPropertyValueChunkWriter() = delete;
    ScanNodesByPropertyValueChunkWriter(const GraphView& view, PropertyTypeID propTypeID, const Primitive& value);
    ScanNodesByPropertyValueChunkWriter(const GraphView& view,
                                        PropertyTypeID propTypeID,
                                        const Primitive& value,
                                        const LabelSetHandle& labelset);
    ScanNodesByPropertyValueChunkWriter(const GraphView& view,
                                        PropertyTypeID propTypeID,
                                        const Primitive& value,
                                        const LabelSetHandle& labelset,
                                        PropertyValueMatch match);
    ~ScanNodesByPropertyValueChunkWriter() override;

    void next() override;

    void setNodeIDs(ColumnNodeIDs* nodeIDs) {
        _nodeIDs = nodeIDs;
    }

    void fill(size_t maxCount);

private:
    // A part's property column and the ID range it covers, which bounds it only when sorted.
    struct PartContainer {
        const TypedPropertyContainer<T>* _container {nullptr};
        EntityID _first;
        EntityID _last;
        bool _sorted {false};
        bool _hasNulls {false};
    };

    PropertyTypeID _propTypeID;
    Primitive _value {};
    PropertyValueMatch _match {PropertyValueMatch::Equal};
    LabelSetHandle _labelset;
    const TypedPropertyContainer<T>* _container {nullptr};
    std::vector<PartContainer> _partContainers;
    std::vector<PartContainer> _newerContainers;
    std::vector<PropertyRange> _wholeContainer;
    LabelSetPropertyIndexer::MatchIterator _labelsetIt;
    std::vector<PropertyRange>::const_iterator _rangeIt;
    std::vector<PropertyRange>::const_iterator _rangeEnd;
    std::span<const Primitive> _values;
    std::span<const EntityID> _ids;
    size_t _offset {0};
    bool _denseIDs {false};
    ColumnNodeIDs* _nodeIDs {nullptr};

    // A part an index covers is read from its segment: the matching nodes are looked up
    // there instead of comparing every row of the column.
    const TypedPropertyIndexSegment<T>* _segment {nullptr};
    std::vector<NodeID> _indexedHits;
    std::vector<uint32_t> _sortedRows;
    std::vector<PropertyRange> _labelsetRanges;
    bool _indexedSliceTaken {false};

    TombstoneFilter _filter;

    void collectPartContainers();
    bool startPart();
    std::span<const uint32_t> matchingRows();
    bool collectIndexedHits(const DataPart& part);
    void collectLabelsetRanges(const DataPart& part);
    size_t fillFromIndexedHits(size_t rows, NodeID* hits);
    void collectNewerContainers(size_t partIndex);
    bool nextSliceInPart();
    void seekSliceAcrossParts();
    void nextSlice();
    size_t scanSlice(size_t rows, NodeID* hits) const;
    size_t dropOverriddenHits(NodeID* hits, size_t count) const;
    void filterTombstones();
};

static_assert(NodeIDsChunkWriter<ScanNodesByPropertyValueChunkWriter<types::UInt64>>);
static_assert(NodeIDsChunkWriter<ScanNodesByPropertyValueChunkWriter<types::Int64>>);
static_assert(NodeIDsChunkWriter<ScanNodesByPropertyValueChunkWriter<types::Double>>);
static_assert(NodeIDsChunkWriter<ScanNodesByPropertyValueChunkWriter<types::String>>);
static_assert(NodeIDsChunkWriter<ScanNodesByPropertyValueChunkWriter<types::Bool>>);

}
