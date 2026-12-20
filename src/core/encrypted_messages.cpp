// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Builds the texts about a file inside an open encrypted project.

#include "core/encrypted_messages.h"

namespace vermilion {

std::string handed_over_message(const std::string& title) {
    return quoted(title) + " is in an encrypted project: Vermilion IDE opens it.";
}

OpenQuestion hand_over_error(const std::string& title, const std::string& why) {
    return OpenQuestion{"Could not open " + quoted(title),
                        "It is in an encrypted project, which only Vermilion IDE opens, and " +
                            why + "."};
}

std::string ide_not_started_reason(const std::string& reason) {
    return "Vermilion IDE could not be started: " + reason;
}

std::string ide_refused_reason(const std::string& reason) {
    return "Vermilion IDE did not take it: " + reason;
}

OpenQuestion encrypted_open_refusal(const std::string& title, const EncryptedPlace& place) {
    if (!place.is_project()) {
        return OpenQuestion{"Could not open " + quoted(title),
                            quoted(title) +
                                " is in an encrypted disk image that was not opened by Vermilion."};
    }
    return OpenQuestion{"Could not open " + quoted(title),
                        quoted(title) + " is in the encrypted project " + place.digits +
                            ". Open the project to edit it."};
}

OpenQuestion encrypted_save_refusal(const std::string& title, const std::string& digits) {
    return OpenQuestion{"Could not save " + quoted(title),
                        "The name chosen is in the encrypted project " + digits +
                            ". Files in an encrypted project are saved from Vermilion IDE, with "
                            "the project open."};
}

std::string encrypted_file_message(const std::string& name, const std::string& digits) {
    return name + " is in the encrypted project " + digits;
}

std::string encrypted_copy_message(const std::string& title, const std::string& digits) {
    return quoted(title) + " is in the encrypted project " + digits +
           ": its recovery copy is kept for Vermilion IDE.";
}

} // namespace vermilion
