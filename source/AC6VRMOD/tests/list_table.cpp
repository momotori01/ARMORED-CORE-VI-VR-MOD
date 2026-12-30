#include "list_table.hpp"
#include <cstdio>
#include <initializer_list>
static int bad;
#define CHECK(x) do { if (!(x)) { printf("line %d: %s\n", __LINE__, #x); ++bad; } } while (0)
struct List { void** table; };
int main() {
    int code[86], driver[86]; void *own[86], *fast[86], *foreign[86];
    for (int i = 0; i < 86; ++i) { own[i] = &code[i]; fast[i] = &code[i]; foreign[i] = &driver[i]; }
    for (int i : {12, 13, 14, 25, 36}) fast[i] = &driver[i];
    ac6::listtable::Table t; List made{own}, sent{own}, open{fast}, strange{foreign};
    CHECK(!t.putBack(&open) && open.table == fast);              // nothing known yet: nothing done
    CHECK(t.learn(&sent, &made) == own);
    CHECK(!t.putBack(&sent) && sent.table == own && !t.back);    // the Windows of today
    CHECK(t.putBack(&open) && open.table == own && t.back == 1); // told once
    open.table = fast; CHECK(!t.putBack(&open) && open.table == own && t.back == 2);
    CHECK(!t.closing(&open) && !t.late);
    open.table = fast; CHECK(t.closing(&open) && !t.closing(&open) && t.late == 2 && open.table == fast);
    CHECK(!t.putBack(&strange) && strange.table == foreign);     // not a table of the runtime
    ac6::listtable::Table u; sent.table = fast; CHECK(u.learn(&sent, &made) == own && u.putBack(&sent) && sent.table == own);
    ac6::listtable::Table v; CHECK(v.learn(&strange, &made) == foreign && !v.putBack(&strange) && strange.table == foreign);
    ac6::listtable::Table w; CHECK(w.learn(&made, nullptr) == own);
    printf(bad ? "list_table: %d wrong\n" : "list_table: ok\n", bad); return bad != 0;
}
