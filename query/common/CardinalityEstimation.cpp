#include "CardinalityEstimation.h"

#include <algorithm>

#include "datapart/DataPart.h"
#include "indexes/PropertyIndexSegment.h"
#include "properties/PropertyManager.h"
#include "reader/GraphReader.h"

using namespace db;

namespace {

size_t propertyRowCount(const PropertyManager& properties, PropertyTypeID property) {
    const auto foundIt = properties.find(property);
    return foundIt == properties.end() ? 0 : foundIt->second->size();
}

}

CardinalityEstimation::CardinalityEstimation(GraphView graphView)
    : _graphView(graphView)
{
}

size_t CardinalityEstimation::estimateNodeCount(const LabelSet& labelset) const {
    GraphReader reader(_graphView);
    if (labelset.empty()) {
        return reader.getNodeCount();
    }
    return reader.getNodeCountMatchingLabelset(labelset.handle());
}

size_t CardinalityEstimation::estimateEdgeCount() const {
    GraphReader reader(_graphView);

    return reader.getEdgeCount();
}

size_t CardinalityEstimation::estimateOutEdgeCount(const LabelSet& labelset) const {
    GraphReader reader(_graphView);

    return reader.getOutEdgeCountMatchingLabelset(labelset.handle());
}

size_t CardinalityEstimation::estimateInEdgeCount(const LabelSet& labelset) const {
    GraphReader reader(_graphView);

    return reader.getInEdgeCountMatchingLabelset(labelset.handle());
}

size_t CardinalityEstimation::estimateNodePropertyScanRows(PropertyTypeID property, std::string_view value) const {
    size_t rows = 0;

    for (const WeakArc<DataPart>& part : _graphView.dataparts()) {
        const PropertyIndexSegment* segment = _graphView.findNodeIndexSegment(part.get(), property);
        const bool stringSegment = segment && part->nodeProperties().tryGetContainer<types::String>(property);

        if (stringSegment) {
            const TypedPropertyIndexSegment<types::String>* typed = static_cast<const TypedPropertyIndexSegment<types::String>*>(segment);
            rows += typed->getEqualRows(value).size();
        } else {
            rows += propertyRowCount(part->nodeProperties(), property);
        }
    }

    return rows;
}

size_t CardinalityEstimation::estimateNodePropertyPrefixScanRows(PropertyTypeID property, std::string_view prefix) const {
    size_t rows = 0;

    for (const WeakArc<DataPart>& part : _graphView.dataparts()) {
        const PropertyIndexSegment* segment = _graphView.findNodeIndexSegment(part.get(), property);
        const bool stringSegment = segment && part->nodeProperties().tryGetContainer<types::String>(property);

        if (stringSegment) {
            const TypedPropertyIndexSegment<types::String>* typed = static_cast<const TypedPropertyIndexSegment<types::String>*>(segment);
            rows += typed->getPrefixRows(prefix).size();
        } else {
            rows += propertyRowCount(part->nodeProperties(), property);
        }
    }

    return rows;
}

size_t CardinalityEstimation::estimateNodePropertyScanRows(PropertyTypeID property) const {
    size_t rows = 0;

    for (const WeakArc<DataPart>& part : _graphView.dataparts()) {
        rows += propertyRowCount(part->nodeProperties(), property);
    }

    return rows;
}

bool CardinalityEstimation::shouldPreferCartesian(const LabelSet& left, const LabelSet& right, size_t queryLimit) const {
    const size_t leftCount = estimateNodeCount(left);
    const size_t rightCount = estimateNodeCount(right);

    // Small cartesian product is cheap enough without a hash join.
    // Ceiling division avoids overflow: leftCount * rightCount < T iff leftCount < ceil(T / rightCount).
    if (rightCount == 0 || leftCount < (SMALL_CARTESIAN_THRESHOLD + rightCount - 1) / rightCount) {
        return true;
    }

    // With a small LIMIT, cartesian can terminate early while VHJ
    // must process full chunks from both sides
    if (queryLimit > 0 && queryLimit <= MAX_LIMIT_FOR_VHJ_HEURISTIC) {
        const size_t largerSide = std::max(leftCount, rightCount);
        if (largerSide > queryLimit * VHJ_LIMIT_RATIO) {
            return true;
        }
    }

    return false;
}

bool CardinalityEstimation::shouldPreferCartesian(const LabelSet& left, const size_t rightCardinality, size_t queryLimit) const {
    const size_t leftCount = estimateNodeCount(left);
    const size_t rightCount = rightCardinality;

    // Small cartesian product is cheap enough without a hash join.
    // Ceiling division avoids overflow: leftCount * rightCount < T iff leftCount < ceil(T / rightCount).
    if (rightCount == 0 || leftCount < (SMALL_CARTESIAN_THRESHOLD + rightCount - 1) / rightCount) {
        return true;
    }

    // With a small LIMIT, cartesian can terminate early while VHJ
    // must process full chunks from both sides
    if (queryLimit > 0 && queryLimit <= MAX_LIMIT_FOR_VHJ_HEURISTIC) {
        const size_t largerSide = std::max(leftCount, rightCount);
        if (largerSide > queryLimit * VHJ_LIMIT_RATIO) {
            return true;
        }
    }

    return false;
}
