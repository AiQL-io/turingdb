#pragma once

#include <stdint.h>
#include <span>
#include <string_view>
#include <vector>

#include "ArcManager.h"
#include "ID.h"
#include "metadata/PropertyType.h"
#include "metadata/SupportedType.h"

namespace db {

class DataPart;
class Index;

template <SupportedType T>
class TypedPropertyContainer;

// The rows of one data part's property column, in value order. The part is immutable,
// so the segment is built once and shared by every commit that sees the part. It holds a
// reference to the part, so the part outlives the rows that point into it.
class PropertyIndexSegment {
public:
    PropertyIndexSegment(const WeakArc<DataPart>& part, PropertyTypeID property, bool isNodeSegment);
    virtual ~PropertyIndexSegment();

    PropertyIndexSegment(const PropertyIndexSegment&) = delete;
    PropertyIndexSegment(PropertyIndexSegment&&) = delete;
    PropertyIndexSegment& operator=(const PropertyIndexSegment&) = delete;
    PropertyIndexSegment& operator=(PropertyIndexSegment&&) = delete;

    const DataPart* getPart() const { return _part.get(); }
    PropertyTypeID getProperty() const { return _property; }
    bool isNodeSegment() const { return _isNodeSegment; }
    size_t getRowCount() const { return _rows.size(); }

    // The segment of the index over the part, nullptr when the part holds no value of
    // the indexed property.
    static PropertyIndexSegment* build(const WeakArc<DataPart>& part, const Index& index);

protected:
    WeakArc<DataPart> _part;
    PropertyTypeID _property;
    bool _isNodeSegment {true};
    std::vector<uint32_t> _rows;
};

template <SupportedType T>
class TypedPropertyIndexSegment final : public PropertyIndexSegment {
public:
    using Primitive = typename T::Primitive;

    TypedPropertyIndexSegment(const WeakArc<DataPart>& part,
                              PropertyTypeID property,
                              bool isNodeSegment,
                              const TypedPropertyContainer<T>& container);
    ~TypedPropertyIndexSegment() override;

    const TypedPropertyContainer<T>& getContainer() const { return *_container; }

    // The rows holding the value, ascending.
    std::span<const uint32_t> getEqualRows(const Primitive& value) const;

    // The rows whose value starts with the prefix, in value order, not row order.
    std::span<const uint32_t> getPrefixRows(std::string_view prefix) const
        requires std::same_as<T, types::String>;

private:
    const TypedPropertyContainer<T>* _container {nullptr};
    std::span<const Primitive> _values;
};

}
