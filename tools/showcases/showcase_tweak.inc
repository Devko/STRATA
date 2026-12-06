// STRATA_TWEAK: try mixer and kit changes on a generated (or --from) project without rebuilding,
// before writing them into the generator. Space-separated KEY=VALUE, applied after build():
//
//   m<field>=byte    a master byte, dsp/buses.hpp's MasterField order (8 CLP, 9 MNO, 10-13 DRUMS)
//   s<field>=byte    a send byte, SendField order (23 RDK, 24 RDR, 25 RLP)
//   w<track>=byte    WID of track 1-8          l<track>=percent   its fader, 100 = 1.0
//   p<track>.<slot>=byte  a kit parameter     d<track>=byte      its duck depth
//   a<track>=byte    SLAP level             t<track>=index     SLAP time (kSlapDivisions)
//   f<track>=byte    SLAP feedback          o<track>=byte      SLAP tone
//   u<track>=index   LFO SLOW (kLfoSlowFactor: 0 x1, 1 x4, 2 x16)
//
//   STRATA_TWEAK="m8=40 m9=60 w3=48 l1=90" build/showcase_dub OUT --arrangement
//
// tools/midi_import/import_project.cpp also reads the same lines from OUTDIR/tweak.txt (# starts
// a comment), which is how an imported song keeps its mixer settings across re-imports.
namespace {

void tweak_apply(Project &project, const char *spec) {
    const char *p = spec;
    while (*p) {
        while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
        if (*p == '#') {                       // a comment, to the end of the line
            while (*p && *p != '\n') p++;
            continue;
        }
        if (!*p) break;
        const char key = *p++;
        const int a = int(std::strtol(p, const_cast<char **>(&p), 10));
        int b = -1;
        if (*p == '.') { p++; b = int(std::strtol(p, const_cast<char **>(&p), 10)); }
        if (*p != '=') { std::fprintf(stderr, "STRATA_TWEAK: bad token near %s\n", p); std::exit(2); }
        p++;
        const int v = int(std::strtol(p, const_cast<char **>(&p), 10));
        const uint8_t byte = uint8_t(v < 0 ? 0 : (v > 255 ? 255 : v));
        KitTrack *k = (a >= 1 && a <= kTracks) ? &project.kit.tracks[a - 1] : nullptr;
        bool ok = true;
        switch (key) {
            case 'm': ok = a >= 0 && a < kMasterFields; if (ok) project.settings.master[a] = byte; break;
            case 's': ok = a >= 0 && a < kSendFields; if (ok) project.settings.sends[a] = byte; break;
            case 'w': ok = k; if (ok) k->width = byte; break;
            case 'l': ok = k; if (ok) k->level = float(v) / 100.0f; break;
            case 'd': ok = k; if (ok) k->duck = byte; break;
            case 'p': ok = k && b >= 0 && b < kKitParams; if (ok) k->params[b] = byte; break;
            case 'a': ok = k; if (ok) k->slap = byte; break;
            case 't': ok = k; if (ok) k->slap_time = byte; break;
            case 'f': ok = k; if (ok) k->slap_feedback = byte; break;
            case 'o': ok = k; if (ok) k->slap_tone = byte; break;
            case 'u': ok = k; if (ok) k->lfo_slow = byte; break;
            default: ok = false;
        }
        if (!ok) { std::fprintf(stderr, "STRATA_TWEAK: cannot apply %c%d\n", key, a); std::exit(2); }
    }
}

void tweak_from_env(Project &project) {
    const char *spec = std::getenv("STRATA_TWEAK");
    if (spec == nullptr) return;
    tweak_apply(project, spec);
    std::printf("STRATA_TWEAK applied: %s\n", spec);
}

}  // namespace
