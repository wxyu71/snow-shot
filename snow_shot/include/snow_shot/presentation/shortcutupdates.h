// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "snow_shot/storage/configurationstore.h"

#include <utility>

namespace snow_shot::presentation {

// Swaps and resets commit several bindings together. Refresh a consumer once per
// transaction, before valueChanged notifications, and ignore identical writes.
template <typename Matches, typename Refresh>
void observeShortcutChanges(storage::ConfigurationStore& store, QObject* owner, Matches matches,
                            Refresh refresh) {
    QObject::connect(&store, &storage::ConfigurationStore::committedKeysChanged, owner,
                     [matches = std::move(matches), refresh = std::move(refresh)](
                         const QStringList& keys) {
                         for (const auto& key : keys) {
                             if (matches(key)) {
                                 refresh();
                                 return;
                             }
                         }
                     });
}

} // namespace snow_shot::presentation
