#include "NLPendingNodes.h"

#include "NLExecutionContext.h"
#include "NLWriteProperties.h"

using namespace db;

NLPendingNodeScan::NLPendingNodeScan(NLExecutionContext* context, ColumnNodeIDs* nodeIDs)
    : _writeBuffer(context->getWriteBuffer()),
    _nodeIDs(nodeIDs),
    _pendingNodeCount(_writeBuffer ? _writeBuffer->numPendingNodes() : 0)
{
    _node = context->getFirstQueryNode();

    if (_pendingNodeCount == 0) {
        return;
    }

    _firstPendingNodeID = committedNodeCount(context->getView());
}

NLPendingNodeScan::~NLPendingNodeScan() {
}

void NLPendingNodeScan::setLabelSet(const LabelSet& labelset) {
    _labelset = LabelSetHandle(labelset);
}

void NLPendingNodeScan::setProperty(PropertyTypeID propertyType,
                                    const CommitWriteBuffer::SupportedTypeVariant& value) {
    _propertyType = propertyType;
    _value.emplace(value);
}

void NLPendingNodeScan::setPropertyPrefix(PropertyTypeID propertyType, std::string_view prefix) {
    _propertyType = propertyType;
    _prefix.emplace(prefix);
}

void NLPendingNodeScan::fill(size_t maxCount) {
    _nodeIDs->clear();

    size_t remainingToMax = maxCount;

    while (remainingToMax > 0 && _node < _pendingNodeCount) {
        const size_t offset = _node;
        _node++;

        if (_writeBuffer->deletedPendingNodes().contains(offset)) {
            continue;
        }

        if (!matches(_writeBuffer->getPendingNode(offset))) {
            continue;
        }

        _nodeIDs->push_back(NodeID(_firstPendingNodeID + offset));

        remainingToMax--;
    }
}

bool NLPendingNodeScan::matches(const CommitWriteBuffer::PendingNode& node) const {
    if (_labelset.isValid() && !node.labelsetHandle.hasAtLeastLabels(_labelset)) {
        return false;
    }

    if (!_value && !_prefix) {
        return true;
    }

    for (const CommitWriteBuffer::UntypedProperty& property : node.properties) {
        if (property.propertyID != _propertyType) {
            continue;
        }

        if (_value && property.value == *_value) {
            return true;
        } else if (_prefix) {
            const std::optional<std::string>* held = std::get_if<std::optional<std::string>>(&property.value);
            if (held && held->has_value() && (*held)->starts_with(*_prefix)) {
                return true;
            }
        }
    }

    return false;
}
