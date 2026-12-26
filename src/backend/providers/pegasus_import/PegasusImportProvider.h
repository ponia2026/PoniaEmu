// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 ponia2026

#pragma once

#include "providers/Provider.h"


namespace providers {
namespace pegasus_import {

// Converts the metadata of game packs made for another Pegasus setup (launch commands for RetroArch on Windows or
// Android) into metadata.ponia.txt, right when the folder is scanned. The original metadata.pegasus.txt is left as it is.
// As PoniaIdent's METADATA.md says, only a metadata.ponia.txt this program wrote is written again. That is one whose "# generator:"
// line names PoniaEmu, or one an earlier version of this import wrote before the line existed (is_old_import): it is rewritten with
// the generator line, so from then on it says who wrote it (the old file is kept as .bak). One written by another program or by hand
// is not touched.
class PegasusImportProvider : public Provider {
    Q_OBJECT

public:
    explicit PegasusImportProvider(QObject* parent = nullptr);

    void prepare(SearchContext&) final;
};

} // namespace pegasus_import
} // namespace providers
