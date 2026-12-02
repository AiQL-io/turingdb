#include "gtest/gtest.h"

#include "metadata/PropertyTypeMap.h"

#include <string>

#include "TuringException.h"

using namespace db;

class PropertyTypeMapTest : public ::testing::Test {
};

TEST_F(PropertyTypeMapTest, createOne) {
    PropertyTypeMap propertyTypeMap;

    const PropertyType name = propertyTypeMap.getOrCreate("name", ValueType::String);
    ASSERT_TRUE(name.isValid());
}

TEST_F(PropertyTypeMapTest, get) {
    PropertyTypeMap propertyTypeMap;

    propertyTypeMap.getOrCreate("name", ValueType::String);
    const auto name = propertyTypeMap.get("name");
    ASSERT_TRUE(name);
}

TEST_F(PropertyTypeMapTest, different) {
    PropertyTypeMap propertyTypeMap;

    const PropertyType name = propertyTypeMap.getOrCreate("name", ValueType::String);
    const PropertyType age = propertyTypeMap.getOrCreate("age", ValueType::UInt64);

    ASSERT_TRUE(name.isValid());
    ASSERT_TRUE(age.isValid());

    ASSERT_NE(name._id, age._id);
}

TEST_F(PropertyTypeMapTest, emptyString) {
    PropertyTypeMap map;

    const PropertyType pt = map.getOrCreate("", ValueType::String);
    ASSERT_TRUE(pt.isValid());
}

TEST_F(PropertyTypeMapTest, capacity) {
    PropertyTypeMap map;

    const size_t capacity = PropertyTypeID::_max;
    for (size_t i = 0; i < capacity; i++) {
        const PropertyType propertyType = map.getOrCreate(std::to_string(i), ValueType::String);
        ASSERT_TRUE(propertyType.isValid());
        ASSERT_EQ(propertyType._id.getValue(), i);
    }
    ASSERT_EQ(map.getCount(), capacity);

    ASSERT_THROW(map.getOrCreate("one_too_many", ValueType::String), TuringException);
    ASSERT_EQ(map.getCount(), capacity);
    ASSERT_FALSE(map.get("one_too_many"));

    const PropertyType first = map.getOrCreate("0", ValueType::String);
    ASSERT_EQ(first._id.getValue(), 0);
    const PropertyType last = map.getOrCreate(std::to_string(capacity - 1), ValueType::String);
    ASSERT_EQ(last._id.getValue(), capacity - 1);
}
