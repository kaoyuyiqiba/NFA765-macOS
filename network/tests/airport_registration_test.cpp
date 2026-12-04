/* Regression for panic C984AF24: borrowed IOMalloc vs Skywalk IOFreeType. */
#include "../airport/RegistrationInfo.hpp"
#include <assert.h>
#include <stdlib.h>
#include <stdio.h>
#include <map>
struct Network { unsigned char bytes[0x108]; };
struct Ethernet { unsigned char bytes[0x130]; };
int main() {
    std::map<void *, size_t> live;
    unsigned attempts = 0, fail = 0;
    auto alloc = [&](size_t n) -> void * {
        if (++attempts == fail) return nullptr;
        void *p = malloc(n); assert(p); live[p] = n; return p;
    };
    auto release = [&](void *p, size_t n) {
        assert(live.count(p) && live[p] == n); live.erase(p); free(p);
    };
    Ethernet source; memset(&source, 0x6c, sizeof(source));
    for (unsigned failure = 0; failure <= 2; ++failure) {
        QwzRegistration::Owner<Network, Ethernet> owner = {};
        Network *n = nullptr; Ethernet *e = nullptr;
        attempts = 0; fail = failure;
        bool ok = owner.install(n, e, source, alloc, release);
        assert(ok == !failure);
        if (ok) {
            assert(n && e && !memcmp(n, &source, sizeof(*n)) && !memcmp(e, &source, sizeof(*e)));
            assert(!owner.install(n, e, source, alloc, release)); // no overwrite/leak
        } else assert(!n && !e && live.empty()); // no partial publication
        owner.reset(&n, &e, release); // stop
        assert(!n && !e && live.empty()); // superclass typed cleanup has nothing to free
        owner.reset(&n, &e, release); // free after stop: no double free
        assert(live.empty());
    }
    // Initialization may fail before superclass expansion blocks exist.
    QwzRegistration::Owner<Network, Ethernet> empty = {};
    empty.reset(nullptr, nullptr, release);
    // Framework-owned slots must never be adopted or cleared.
    Network foreignN = {}; Ethernet foreignE = {};
    Network *n = &foreignN; Ethernet *e = &foreignE;
    assert(!empty.install(n, e, source, alloc, release));
    empty.reset(&n, &e, release);
    assert(n == &foreignN && e == &foreignE && live.empty());
    // Final release without stop also withdraws both borrowed pointers.
    n = nullptr; e = nullptr; fail = 0;
    assert(empty.install(n, e, source, alloc, release));
    empty.reset(&n, &e, release);
    assert(!n && !e && live.empty());
    puts("airport registration ownership/failure/stop/free tests: OK");
}
