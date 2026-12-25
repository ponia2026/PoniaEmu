// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 ponia2026

#pragma once

#include "providers/Provider.h"


namespace providers {
namespace emuelec_import {

// Converts an EmuELEC / EmulationStation ROM drive (one folder per system, each with a gamelist.xml) into metadata.ponia.txt, right
// when the folder is scanned, by the same rules as PoniaMDM. The gamelists are left as they are. A system folder that already has a
// metadata.ponia.txt written by someone else, or a metadata.pegasus.txt (Pegasus Import's job), is not touched. A conversion is done
// again when the gamelist or the folder changed after it.
class EmuelecImportProvider : public Provider {
    Q_OBJECT

public:
    explicit EmuelecImportProvider(QObject* parent = nullptr);

    void prepare(SearchContext&) final;
};

} // namespace emuelec_import
} // namespace providers
