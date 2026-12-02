#pragma once

#include <string>
#include <string_view>

#include "ID.h"
#include "metadata/PropertyType.h"

namespace db {

// The declaration made by CREATE INDEX: which property of the nodes or of the edges is
// indexed. The values live in one PropertyIndexSegment per data part, which the commits
// that see that part share.
class Index {
public:
    Index(std::string_view name, PropertyType property, bool isNodeIndex);
    ~Index();

    Index(const Index&) = delete;
    Index(Index&&) = delete;
    Index& operator=(const Index&) = delete;
    Index& operator=(Index&&) = delete;

    std::string_view name() const { return _name; }
    PropertyTypeID property() const { return _property._id; }
    ValueType valueType() const { return _property._valueType; }
    bool isNodeIndex() const { return _isNodeIndex; }

    static bool isIndexable(ValueType valueType);

private:
    std::string _name;
    PropertyType _property;
    bool _isNodeIndex {true};
};

}
