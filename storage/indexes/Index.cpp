#include "Index.h"

using namespace db;

Index::Index(std::string_view name, PropertyType property, bool isNodeIndex)
    : _name(name),
    _property(property),
    _isNodeIndex(isNodeIndex)
{
}

Index::~Index() {
}

bool Index::isIndexable(ValueType valueType) {
    switch (valueType) {
        case ValueType::Int64:
        case ValueType::UInt64:
        case ValueType::Double:
        case ValueType::String:
        case ValueType::Bool:
            return true;
        break;
        default:
            return false;
        break;
    }
}
