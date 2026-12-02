#include <gtest/gtest.h>

#include <string>
#include <string_view>
#include <vector>

#include "CallV3Test.h"
#include "StringRowSink.h"

using namespace turing::test;

// The scans by property value of ScanByPropertyValueV3Test, over a graph whose `name` and
// `age` properties are indexed: every part is then read from its index segment, and the
// rows must be the ones the column scan returns.
class PropertyIndexV3Test : public CallV3Test {
public:
    void initialize() override {
        CallV3Test::initialize();
        runWrite("CREATE INDEX byName FOR (n) ON n.name");
        runWrite("CREATE INDEX byAge FOR (n) ON n.age");
    }

protected:
    void expectSortedRows(std::string_view query, const std::vector<StringRowSink::Row>& expected) {
        StringRowSink sink;
        runQuery(query, sink);

        std::vector<StringRowSink::Row> rows;
        sink.sortedRows(rows);
        EXPECT_EQ(rows, expected) << query;
    }

    std::string dbProgramOf(std::string_view query) {
        StringRowSink sink;
        runQuery(std::string {"EXPLAIN (db) "} + std::string {query}, sink);

        for (const StringRowSink::Row& row : sink.getRows()) {
            if (row.front() == "db") {
                return row.back();
            }
        }

        return {};
    }

    std::string indexSizeOf(std::string_view indexName) {
        StringRowSink sink;
        runQuery("CALL db.showIndexes() YIELD name, size RETURN name, size", sink);

        for (const StringRowSink::Row& row : sink.getRows()) {
            if (row.front() == indexName) {
                return row.back();
            }
        }

        return {};
    }
};

TEST_F(PropertyIndexV3Test, stringEquality) {
    expectSortedRows("MATCH (n) WHERE n.name = 'Remy' RETURN n", {{"0"}});
    expectSortedRows("MATCH (n) WHERE n.name = 'Nobody' RETURN n", {});
}

TEST_F(PropertyIndexV3Test, integerEquality) {
    expectSortedRows("MATCH (n) WHERE n.age = 32 RETURN n.name", {{"Adam"}, {"Remy"}});
}

TEST_F(PropertyIndexV3Test, yieldsInScanOrder) {
    StringRowSink sink;
    runQuery("MATCH (n) WHERE n.age = 32 RETURN n", sink);

    const std::vector<StringRowSink::Row> expected {{"0"}, {"1"}};
    EXPECT_EQ(sink.getRows(), expected);
}

TEST_F(PropertyIndexV3Test, labelledScanKeepsOnlyTheLabelledNodes) {
    expectSortedRows("MATCH (n:Person) WHERE n.name = 'Remy' RETURN n", {{"0"}});
    expectSortedRows("MATCH (n:Interest) WHERE n.name = 'Remy' RETURN n", {});
    expectSortedRows("MATCH (n:Founder) WHERE n.age = 32 RETURN n.name", {{"Adam"}, {"Remy"}});
}

TEST_F(PropertyIndexV3Test, aValueOverwrittenInALaterCommitNoLongerMatches) {
    runWrite("MATCH (n {name: 'Remy'}) SET n.age = 40");

    expectSortedRows("MATCH (n) WHERE n.age = 32 RETURN n.name", {{"Adam"}});
    expectSortedRows("MATCH (n) WHERE n.age = 40 RETURN n.name", {{"Remy"}});
    expectSortedRows("MATCH (n:Person) WHERE n.age = 32 RETURN n.name", {{"Adam"}});
}

TEST_F(PropertyIndexV3Test, aValueOverwrittenTwiceMatchesOnlyTheLatest) {
    runWrite("MATCH (n {name: 'Remy'}) SET n.age = 40");
    runWrite("MATCH (n {name: 'Remy'}) SET n.age = 41");

    expectSortedRows("MATCH (n) WHERE n.age = 32 RETURN n.name", {{"Adam"}});
    expectSortedRows("MATCH (n) WHERE n.age = 40 RETURN n.name", {});
    expectSortedRows("MATCH (n) WHERE n.age = 41 RETURN n.name", {{"Remy"}});
}

TEST_F(PropertyIndexV3Test, aValueRewrittenToItselfMatchesOnce) {
    runWrite("MATCH (n {name: 'Adam'}) SET n.age = 32");

    expectSortedRows("MATCH (n) WHERE n.age = 32 RETURN n.name", {{"Adam"}, {"Remy"}});
}

TEST_F(PropertyIndexV3Test, aDeletedNodeNoLongerMatches) {
    runWrite("MATCH (n {name: 'Adam'}) DETACH DELETE n");

    expectSortedRows("MATCH (n) WHERE n.age = 32 RETURN n.name", {{"Remy"}});
    expectSortedRows("MATCH (n) WHERE n.name = 'Adam' RETURN n", {});
}

// A write used to drop the index of every property it touched. Now the new part gets a
// segment of its own and the index keeps covering the parts before it.
TEST_F(PropertyIndexV3Test, aCreatedNodeIsIndexedInItsOwnPart) {
    StringRowSink before;
    runQuery("CALL db.showIndexes() YIELD name RETURN name", before);
    EXPECT_EQ(before.getRows().size(), 2u);

    runWrite("CREATE (n:Person {name: 'Zoe', age: 32})");

    expectSortedRows("MATCH (n) WHERE n.name = 'Zoe' RETURN n.age", {{"32"}});
    expectSortedRows("MATCH (n) WHERE n.age = 32 RETURN n.name", {{"Adam"}, {"Remy"}, {"Zoe"}});

    StringRowSink after;
    runQuery("CALL db.showIndexes() YIELD name RETURN name", after);
    EXPECT_EQ(after.getRows().size(), 2u);
}

TEST_F(PropertyIndexV3Test, theIndexCountsTheRowsOfEveryPart) {
    StringRowSink named;
    runQuery("MATCH (n) WHERE n.name IS NOT NULL RETURN count(n)", named);
    const std::string namedNodes = named.getRows().front().front();

    EXPECT_EQ(indexSizeOf("byName"), namedNodes);

    runWrite("CREATE (n:Person {name: 'Zoe'})");

    EXPECT_EQ(indexSizeOf("byName"), std::to_string(std::stoul(namedNodes) + 1));
}

TEST_F(PropertyIndexV3Test, droppingTheIndexKeepsTheRows) {
    runWrite("DROP INDEX byName");

    expectSortedRows("MATCH (n) WHERE n.name = 'Remy' RETURN n", {{"0"}});
    expectSortedRows("CALL db.showIndexes() YIELD name RETURN name", {{"byAge"}});
}

// With both conjuncts indexed, the scan leads with the one whose index holds fewer
// matches: one node is named Remy, two are 32.
TEST_F(PropertyIndexV3Test, theConjunctWithFewerMatchesLeadsTheScan) {
    const std::string_view query = "MATCH (n) WHERE n.age = 32 AND n.name = 'Remy' RETURN n";
    expectSortedRows(query, {{"0"}});

    const std::string program = dbProgramOf(query);
    EXPECT_NE(program.find("db.scan_nodes_by_property_value(\"name\""), std::string::npos) << program;
}

TEST_F(PropertyIndexV3Test, theSelectiveConjunctLeadsWhicheverComesFirst) {
    const std::string_view query = "MATCH (n) WHERE n.name = 'Remy' AND n.age = 32 RETURN n";
    expectSortedRows(query, {{"0"}});

    const std::string program = dbProgramOf(query);
    EXPECT_NE(program.find("db.scan_nodes_by_property_value(\"name\""), std::string::npos) << program;
}

TEST_F(PropertyIndexV3Test, theSelectiveConjunctLeadsFromTheMiddle) {
    const std::string_view query = "MATCH (n) WHERE n.isFrench = true AND n.name = 'Remy' AND n.age = 32 RETURN n";
    expectSortedRows(query, {{"0"}});

    const std::string program = dbProgramOf(query);
    EXPECT_NE(program.find("db.scan_nodes_by_property_value(\"name\""), std::string::npos) << program;
}

TEST_F(PropertyIndexV3Test, aPropertyThatCannotBeIndexedIsRejected) {
    runWrite("MATCH (n {name: 'Remy'}) SET n.tags = ['a', 'b']");

    runWriteExpectingError("CREATE INDEX byTags FOR (n) ON n.tags", "cannot be indexed");
}

TEST_F(PropertyIndexV3Test, startsWithReturnsTheMatchingNodes) {
    expectSortedRows("MATCH (n) WHERE n.name STARTS WITH 'Ma' RETURN n.name", {{"Martina"}, {"Maxime"}});
    expectSortedRows("MATCH (n) WHERE n.name STARTS WITH 'Zz' RETURN n.name", {});
    expectSortedRows("MATCH (n:Person) WHERE n.name STARTS WITH 'Ma' RETURN n.name", {{"Martina"}, {"Maxime"}});
}

TEST_F(PropertyIndexV3Test, startsWithFusesIntoAPrefixScan) {
    const std::string program = dbProgramOf("MATCH (n) WHERE n.name STARTS WITH 'Ma' RETURN n");
    EXPECT_NE(program.find("{prefix}"), std::string::npos) << program;
}

TEST_F(PropertyIndexV3Test, startsWithSeesWritesOfLaterParts) {
    runWrite("MATCH (n {name: 'Maxime'}) SET n.name = 'Max'");
    runWrite("CREATE (n:Person {name: 'Mallory'})");
    runWrite("MATCH (n {name: 'Martina'}) DETACH DELETE n");

    expectSortedRows("MATCH (n) WHERE n.name STARTS WITH 'Ma' RETURN n.name", {{"Mallory"}, {"Max"}});
    expectSortedRows("MATCH (n) WHERE n.name STARTS WITH 'Maxi' RETURN n.name", {});
}

TEST_F(PropertyIndexV3Test, anEmptyPrefixMatchesEveryNamedNode) {
    StringRowSink everyNamed;
    runQuery("MATCH (n) WHERE n.name IS NOT NULL RETURN count(n)", everyNamed);

    StringRowSink prefixed;
    runQuery("MATCH (n) WHERE n.name STARTS WITH '' RETURN count(n)", prefixed);

    EXPECT_EQ(prefixed.getRows(), everyNamed.getRows());
}
