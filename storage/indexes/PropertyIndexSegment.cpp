#include "PropertyIndexSegment.h"

#include <math.h>
#include <stdint.h>
#include <algorithm>
#include <limits>
#include <numeric>
#include <type_traits>

#include "datapart/DataPart.h"
#include "indexes/Index.h"
#include "metadata/PropertyTypeDispatcher.h"
#include "properties/PropertyContainer.h"
#include "properties/PropertyManager.h"

#include "BioAssert.h"

using namespace db;

namespace {

// A strict weak order over the stored values: NaN sorts after every number, so that the
// sort stays well defined, and no lookup ever matches it.
template <typename P>
bool precedes(const P& lhs, const P& rhs) {
    if constexpr (std::is_floating_point_v<P>) {
        if (isnan(rhs)) {
            return !isnan(lhs);
        } else if (isnan(lhs)) {
            return false;
        }
    }

    return lhs < rhs;
}

template <typename P>
bool isUnmatchable(const P& value) {
    if constexpr (std::is_floating_point_v<P>) {
        return isnan(value);
    } else {
        return false;
    }
}

}

PropertyIndexSegment::PropertyIndexSegment(const WeakArc<DataPart>& part,
                                           PropertyTypeID property,
                                           bool isNodeSegment)
    : _part(part),
    _property(property),
    _isNodeSegment(isNodeSegment)
{
}

PropertyIndexSegment::~PropertyIndexSegment() {
}

PropertyIndexSegment* PropertyIndexSegment::build(const WeakArc<DataPart>& part, const Index& index) {
    const PropertyManager& properties = index.isNodeIndex() ? part->nodeProperties() : part->edgeProperties();
    const PropertyTypeID property = index.property();

    const auto buildTyped = [&]<SupportedType T>() -> PropertyIndexSegment* {
        if constexpr (std::same_as<T, types::Int64>
                      || std::same_as<T, types::UInt64>
                      || std::same_as<T, types::Double>
                      || std::same_as<T, types::String>
                      || std::same_as<T, types::Bool>) {
            const TypedPropertyContainer<T>* container = properties.tryGetContainer<T>(property);
            if (!container || container->size() == 0) {
                return nullptr;
            }

            return new TypedPropertyIndexSegment<T>(part, property, index.isNodeIndex(), *container);
        } else {
            return nullptr;
        }
    };

    return PropertyTypeDispatcher {index.valueType()}.execute(buildTyped);
}

template <SupportedType T>
TypedPropertyIndexSegment<T>::TypedPropertyIndexSegment(const WeakArc<DataPart>& part,
                                                        PropertyTypeID property,
                                                        bool isNodeSegment,
                                                        const TypedPropertyContainer<T>& container)
    : PropertyIndexSegment(part, property, isNodeSegment),
    _container(&container),
    _values(container.getSpan(0, container.size()))
{
    const size_t rowCount = _values.size();
    bioassert(rowCount <= std::numeric_limits<uint32_t>::max(), "A data part holds more rows than an index segment can address");

    _rows.resize(rowCount);
    std::iota(_rows.begin(), _rows.end(), uint32_t {0});

    const std::span<const Primitive> values = _values;
    const auto byValueThenRow = [values](uint32_t lhs, uint32_t rhs) {
        if (precedes(values[lhs], values[rhs])) {
            return true;
        } else if (precedes(values[rhs], values[lhs])) {
            return false;
        } else {
            return lhs < rhs;
        }
    };

    std::sort(_rows.begin(), _rows.end(), byValueThenRow);
}

template <SupportedType T>
TypedPropertyIndexSegment<T>::~TypedPropertyIndexSegment() {
}

template <SupportedType T>
std::span<const uint32_t> TypedPropertyIndexSegment<T>::getEqualRows(const Primitive& value) const {
    if (isUnmatchable(value)) {
        return {};
    }

    const std::span<const Primitive> values = _values;
    const auto rowPrecedesValue = [values](uint32_t row, const Primitive& wanted) {
        return precedes(values[row], wanted);
    };
    const auto valuePrecedesRow = [values](const Primitive& wanted, uint32_t row) {
        return precedes(wanted, values[row]);
    };

    const auto first = std::lower_bound(_rows.begin(), _rows.end(), value, rowPrecedesValue);
    const auto last = std::upper_bound(first, _rows.end(), value, valuePrecedesRow);

    return {first, last};
}

template <SupportedType T>
std::span<const uint32_t> TypedPropertyIndexSegment<T>::getPrefixRows(std::string_view prefix) const
    requires std::same_as<T, types::String>
{
    const std::span<const Primitive> values = _values;
    const auto rowPrecedesPrefix = [values](uint32_t row, std::string_view wanted) {
        return values[row] < wanted;
    };
    const auto startsWithPrefix = [values, prefix](uint32_t row) {
        return values[row].starts_with(prefix);
    };

    const auto first = std::lower_bound(_rows.begin(), _rows.end(), prefix, rowPrecedesPrefix);
    const auto last = std::partition_point(first, _rows.end(), startsWithPrefix);

    return {first, last};
}

namespace db {

template class TypedPropertyIndexSegment<types::Int64>;
template class TypedPropertyIndexSegment<types::UInt64>;
template class TypedPropertyIndexSegment<types::Double>;
template class TypedPropertyIndexSegment<types::String>;
template class TypedPropertyIndexSegment<types::Bool>;

}
