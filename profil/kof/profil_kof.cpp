#include "profil_kof.h"
#include <cstdlib>
namespace {
struct Profil final : GsvkProfil {
    const char *nama() const override { return "KOF 2006"; }
};
}
GsvkProfil *kofProfil()
{
    static Profil p; const char *e = std::getenv("KOF_PROFIL_GS");
    return e && e[0] == '0' ? nullptr : &p;
}
