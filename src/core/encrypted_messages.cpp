// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Builds the texts about a file inside an open encrypted project.

#include "core/encrypted_messages.h"
#include "core/translate.h"

namespace vermilion {

OpenQuestion encrypted_open_refusal(const std::string& title, const EncryptedPlace& place) {
    const std::string message = fill(tr("Could not open “{title}”"), {{"title", title}});
    if (!place.is_project()) {
        return OpenQuestion{message, fill(tr("“{title}” is in an encrypted disk image that was not "
                                             "opened by Vermilion."),
                                          {{"title", title}})};
    }
    return OpenQuestion{message,
                        fill(tr("“{title}” is in the encrypted project {project}. Open the "
                                "project in Vermilion IDE to edit it."),
                             {{"title", title}, {"project", place.digits}})};
}

OpenQuestion encrypted_save_refusal(const std::string& title, const std::string& digits) {
    return OpenQuestion{
        fill(tr("Could not save “{title}”"), {{"title", title}}),
        fill(tr("The name chosen is in the encrypted project {project}. Files in an encrypted "
                "project are saved from Vermilion IDE, with the project open."),
             {{"project", digits}})};
}

std::string encrypted_file_message(const std::string& name, const std::string& digits) {
    return fill(tr("{file} is in the encrypted project {project}"),
                {{"file", name}, {"project", digits}});
}

std::string encrypted_copy_message(const std::string& title, const std::string& digits) {
    return fill(tr("“{title}” is in the encrypted project {project}: its recovery copy is kept for "
                   "Vermilion IDE."),
                {{"title", title}, {"project", digits}});
}

} // namespace vermilion
