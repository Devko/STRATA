// The starter projects, built into the app (docs/DESIGN_NOTES.md, "Starter projects in the app").
//
// The Enaga Apps page installs APP.ENA alone, so the starter projects the card builder puts on a
// card (content/starter/projects) never arrive on a unit set up that way. The app carries them
// packed instead: core/starterdata.cpp is generated from content/starter by
// tools/starter_pack.py, about 33 KB for the ten projects' 8 MB, and the PROJECTS page's file
// menu (ADD STARTERS) writes them to the card, one file per main-loop pass (app/storage.cpp,
// Job::starters). Nothing here runs at boot.
//
// A project's files are in the order they are written, PROJECT.BIN last, so a card pulled midway
// leaves a folder that is not a project yet rather than one with its banks missing.
#pragma once

#include <cstdint>

namespace strata {

struct StarterFile {
    const char *leaf;          // "BANK_A.BIN"
    uint32_t raw_bytes;        // the file's size on the card
    uint32_t offset;           // where its packed stream starts in starter_packed()
    uint32_t packed_bytes;
};

struct StarterProject {
    const char *name;          // the folder in PROJECTS/
    uint16_t first_file;       // index into starter_file()
    uint8_t file_count;
};

// The generated tables (core/starterdata.cpp).
const uint8_t *starter_packed();
uint32_t starter_packed_bytes();
int starter_project_count();
const StarterProject &starter_project(int index);
int starter_file_count();
const StarterFile &starter_file(int index);

// One file unpacked into `out` (`max` bytes). Its size, or -1 when it does not fit or the
// stream is damaged (core/lzunpack.hpp).
int32_t starter_unpack(const StarterFile &file, uint8_t *out, uint32_t max);

}  // namespace strata
