#pragma once

#include <string>
#include <vector>

#include "DumpResult.h"
#include "metadata/PropertyType.h"

namespace fs {
class FilePageReader;
}

namespace db {

struct IndexDeclaration {
    std::string _name;
    PropertyType _property;
    bool _isNodeIndex {true};
};

class IndexesLoader {
public:
    explicit IndexesLoader(fs::FilePageReader& reader);
    ~IndexesLoader();

    [[nodiscard]] DumpResult<void> load(std::vector<IndexDeclaration>& declarations);

private:
    fs::FilePageReader& _reader;
};

}
