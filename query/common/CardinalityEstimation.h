#pragma once

#include <string_view>

#include "views/GraphView.h"
#include "metadata/LabelSet.h"

namespace db {

class CardinalityEstimation {
public:
    static constexpr size_t SMALL_CARTESIAN_THRESHOLD = 100000;

    // When the query has a small LIMIT, cartesian product can stop early
    // while VHJ must process full chunks from both sides.  Skip VHJ when
    // the larger input side exceeds queryLimit * VHJ_LIMIT_RATIO.
    static constexpr size_t VHJ_LIMIT_RATIO = 200;
    static constexpr size_t MAX_LIMIT_FOR_VHJ_HEURISTIC = 10000;

    explicit CardinalityEstimation(GraphView graphView);

    // Estimate number of nodes matching a label set.
    // Returns total node count if labelset is empty.
    size_t estimateNodeCount(const LabelSet& labelset) const;

    // Estimate the number of edges a scan of them selects. The graph keeps no per-type
    // tally, so an edge type narrows the scan without narrowing this: the whole edge
    // count is what a by-type scan is read at, an upper bound on its rows.
    size_t estimateEdgeCount() const;

    // The edges a scan of the out-edge (in-edge) index walks under a label set: those of the
    // nodes matching it, deleted ones included.
    size_t estimateOutEdgeCount(const LabelSet& labelset) const;
    size_t estimateInEdgeCount(const LabelSet& labelset) const;

    // The rows a scan of the nodes' string property walks to find the value: the matches
    // in the parts an index covers, and every row of the property in the others.
    size_t estimateNodePropertyScanRows(PropertyTypeID property, std::string_view value) const;

    // The same for the values starting with the prefix.
    size_t estimateNodePropertyPrefixScanRows(PropertyTypeID property, std::string_view prefix) const;

    // The rows a scan of the nodes' property walks when the value cannot be looked up.
    size_t estimateNodePropertyScanRows(PropertyTypeID property) const;

    // Returns true when cartesian product + filter is likely cheaper
    // than value hash join, either because the product is small or
    // because a small LIMIT makes early-termination effective.
    bool shouldPreferCartesian(const LabelSet& left, const LabelSet& right, size_t queryLimit) const;

    // Covers the case rhs expression is not var node ( e.g. a yielded item)
    bool shouldPreferCartesian(const LabelSet& left, size_t rightCardinality, size_t queryLimit) const;

private:
    GraphView _graphView;
};
}
