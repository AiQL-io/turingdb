#pragma once

#include <memory>
#include <string_view>
#include <vector>

#include "ArcManager.h"
#include "Index.h"
#include "PropertyIndexSegment.h"

#include "ID.h"

namespace db {

class CommitHistory;

class IndexManager {
public:
    IndexManager();
    ~IndexManager();

    [[nodiscard]] WeakArc<Index> createIndex(std::string_view indexName, PropertyType property, bool isNodeIndex);

    // The index a dumped commit declares. Commits loaded from one graph share it, as the
    // commits that declared it did.
    [[nodiscard]] WeakArc<Index> loadIndex(std::string_view indexName, PropertyType property, bool isNodeIndex);

    // Gives every data part of the history a segment of every index it declares, and
    // forgets the segments of parts or indexes the history no longer holds.
    void indexDataParts(CommitHistory& history);

    // Segments hold their data part, so they are released before the parts are.
    void clear();

private:
    std::unique_ptr<ArcManager<Index>> _indexes;
    std::vector<WeakArc<Index>> _loadedIndexes;
    std::unique_ptr<ArcManager<PropertyIndexSegment>> _segments;
};

}
