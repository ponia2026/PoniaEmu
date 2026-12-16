// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Equuleus Works

#pragma once

#include "providers/Provider.h"


namespace providers {
namespace pegasus_import {

// Converts the metadata of game packs made for another Pegasus setup (launch commands for RetroArch on Windows or
// Android) into metadata.ponia.txt, right when the folder is scanned. The original metadata.pegasus.txt is left as it is.
// A folder that already has a metadata.ponia.txt (written by PoniaMDM, by this provider or by hand) is not touched.
class PegasusImportProvider : public Provider {
    Q_OBJECT

public:
    explicit PegasusImportProvider(QObject* parent = nullptr);

    void prepare(SearchContext&) final;
};

} // namespace pegasus_import
} // namespace providers
