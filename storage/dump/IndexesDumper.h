#pragma once

#include <span>

#include "ArcManager.h"
#include "DumpResult.h"

namespace fs {
class FilePageWriter;
}

namespace db {

class Index;

class IndexesDumper {
public:
    explicit IndexesDumper(fs::FilePageWriter& writer);
    ~IndexesDumper();

    [[nodiscard]] DumpResult<void> dump(std::span<const WeakArc<Index>> indexes);

private:
    fs::FilePageWriter& _writer;
};

}
