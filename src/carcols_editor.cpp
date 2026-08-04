#include "carcols_editor.h"
#include "debug_log.h"
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>
#include <windows.h>

namespace {

bool CopyFileToBackup(const char* filePath, std::string* errorOut) {
    const std::string src(filePath);
    const std::string bak = src + ".bak";
    if (!CopyFileA(src.c_str(), bak.c_str(), FALSE)) {
        if (errorOut != nullptr) {
            *errorOut = "Could not create backup (.bak).";
        }
        return false;
    }
    return true;
}

bool ReadWholeFile(const char* filePath, std::string* contentOut) {
    std::ifstream in(filePath, std::ios::binary);
    if (!in) {
        return false;
    }
    std::ostringstream ss;
    ss << in.rdbuf();
    *contentOut = ss.str();
    return true;
}

bool WriteWholeFile(const char* filePath, const std::string& content) {
    std::ofstream out(filePath, std::ios::binary | std::ios::trunc);
    if (!out) {
        return false;
    }
    out.write(content.data(), static_cast<std::streamsize>(content.size()));
    return out.good();
}

size_t FindTagInsensitive(const std::string& haystack, const char* tag, size_t from = 0) {
    const size_t tagLen = std::strlen(tag);
    if (tagLen == 0 || from >= haystack.size()) {
        return std::string::npos;
    }
    for (size_t i = from; i + tagLen <= haystack.size(); ++i) {
        bool match = true;
        for (size_t j = 0; j < tagLen; ++j) {
            const char a = haystack[i + j];
            const char b = tag[j];
            if (a >= 'A' && a <= 'Z') {
                if (a != b && (a + 32) != b) {
                    match = false;
                    break;
                }
            } else if (b >= 'A' && b <= 'Z') {
                if (a != b && a != (b + 32)) {
                    match = false;
                    break;
                }
            } else if (a != b) {
                match = false;
                break;
            }
        }
        if (match) {
            return i;
        }
    }
    return std::string::npos;
}

bool TagNameMatchesInsensitive(const std::string& content, size_t openBracketPos,
                               const char* tagName) {
    const size_t tagLen = std::strlen(tagName);
    if (openBracketPos + 1 + tagLen >= content.size()) {
        return false;
    }
    if (content[openBracketPos] != '<') {
        return false;
    }
    for (size_t i = 0; i < tagLen; ++i) {
        const char a = content[openBracketPos + 1 + i];
        const char b = tagName[i];
        if (a >= 'A' && a <= 'Z') {
            if (a != b && (a + 32) != b) {
                return false;
            }
        } else if (b >= 'A' && b <= 'Z') {
            if (a != b && a != (b + 32)) {
                return false;
            }
        } else if (a != b) {
            return false;
        }
    }

    const char after = content[openBracketPos + 1 + tagLen];
    return after == '>' || after == ' ' || after == '/' || after == '\t' || after == '\r' ||
           after == '\n';
}

size_t FindOpeningTagInsensitive(const std::string& content, const char* tagName,
                                 size_t from = 0, size_t to = std::string::npos) {
    if (to == std::string::npos) {
        to = content.size();
    }

    const std::string needle = std::string("<") + tagName;
    size_t pos = from;
    while (pos < to) {
        const size_t found = FindTagInsensitive(content, needle.c_str(), pos);
        if (found == std::string::npos || found >= to) {
            return std::string::npos;
        }
        if (TagNameMatchesInsensitive(content, found, tagName)) {
            return found;
        }
        pos = found + 1;
    }
    return std::string::npos;
}

size_t FindClosingTag(const std::string& content, const char* tagName, size_t openTagStart) {
    const std::string openNeedle = std::string("<") + tagName;
    const std::string closeNeedle = std::string("</") + tagName + ">";

    size_t pos = content.find('>', openTagStart);
    if (pos == std::string::npos) {
        return std::string::npos;
    }
    pos += 1;

    size_t depth = 1;
    while (pos < content.size()) {
        const size_t nextOpen = FindTagInsensitive(content, openNeedle.c_str(), pos);
        const size_t nextClose = FindTagInsensitive(content, closeNeedle.c_str(), pos);
        if (nextClose == std::string::npos) {
            return std::string::npos;
        }
        if (nextOpen != std::string::npos && nextOpen < nextClose &&
            TagNameMatchesInsensitive(content, nextOpen, tagName)) {
            depth += 1;
            pos = nextOpen + openNeedle.size();
            continue;
        }
        depth -= 1;
        pos = nextClose + closeNeedle.size();
        if (depth == 0) {
            return pos;
        }
    }
    return std::string::npos;
}

size_t FindExactOpeningTag(const std::string& content, const char* exactTag, size_t from = 0,
                           size_t to = std::string::npos) {
    if (to == std::string::npos) {
        to = content.size();
    }

    const std::string needle = std::string("<") + exactTag;
    for (size_t pos = from; pos + needle.size() < to; ++pos) {
        if (content.compare(pos, needle.size(), needle) != 0) {
            continue;
        }
        const char after = content[pos + needle.size()];
        if (after == '>' || after == ' ' || after == '\t' || after == '/') {
            return pos;
        }
    }
    return std::string::npos;
}

// GTA V carcols: <Sirens><Item>…<sirens><Item>…</Item>…</sirens></Item></Sirens>
// Individual light entries live in the nested lowercase <sirens> block.
size_t FindNestedSirenListStart(const std::string& content, size_t sirensOpen,
                                size_t sirensClose) {
    return FindExactOpeningTag(content, "sirens", sirensOpen + 1, sirensClose);
}

bool ItemBlockHasDirectFlashiness(const std::string& content, size_t itemStart, size_t itemEnd) {
    const size_t firstNestedItem =
        FindTagInsensitive(content, "<Item", itemStart + 5);
    const size_t searchEnd =
        (firstNestedItem != std::string::npos && firstNestedItem < itemEnd) ? firstNestedItem
                                                                              : itemEnd;
    return FindTagInsensitive(content.substr(itemStart, searchEnd - itemStart), "<flashiness") !=
           std::string::npos;
}

bool FindSirenItemByComment(const std::string& content, size_t searchStart, size_t searchEnd,
                            int index1Based, size_t* itemStartOut, size_t* itemEndOut) {
    char commentNeedle[64];
    std::snprintf(commentNeedle, sizeof(commentNeedle), "<!-- Siren %d -->", index1Based);
    const std::string block = content.substr(searchStart, searchEnd - searchStart);
    const size_t commentPos = block.find(commentNeedle);
    if (commentPos == std::string::npos) {
        return false;
    }

    const size_t absComment = searchStart + commentPos;
    const size_t itemOpen = FindTagInsensitive(content, "<Item", absComment);
    if (itemOpen == std::string::npos || itemOpen >= searchEnd) {
        return false;
    }

    const size_t itemClose = FindClosingTag(content, "Item", itemOpen);
    if (itemClose == std::string::npos || itemClose > searchEnd) {
        return false;
    }

    if (itemStartOut != nullptr) {
        *itemStartOut = itemOpen;
    }
    if (itemEndOut != nullptr) {
        *itemEndOut = itemClose;
    }
    return true;
}

int CountSirenItemsInRange(const std::string& content, size_t listStart, size_t listEnd) {
    int count = 0;
    size_t pos = listStart;
    while (pos < listEnd) {
        const size_t itemOpen = FindTagInsensitive(content, "<Item", pos);
        if (itemOpen == std::string::npos || itemOpen >= listEnd) {
            break;
        }
        const size_t itemClose = FindClosingTag(content, "Item", itemOpen);
        if (itemClose == std::string::npos || itemClose > listEnd) {
            break;
        }
        if (ItemBlockHasDirectFlashiness(content, itemOpen, itemClose)) {
            count += 1;
        }
        pos = itemClose;
    }
    return count;
}

size_t FindNthSirenItemWithFlashiness(const std::string& content, size_t listStart,
                                      size_t listEnd, int index1Based, size_t* itemStartOut,
                                      size_t* itemEndOut) {
    if (index1Based <= 0) {
        return std::string::npos;
    }

    size_t pos = listStart;
    int seen = 0;
    while (pos < listEnd) {
        const size_t itemOpen = FindTagInsensitive(content, "<Item", pos);
        if (itemOpen == std::string::npos || itemOpen >= listEnd) {
            break;
        }
        const size_t itemClose = FindClosingTag(content, "Item", itemOpen);
        if (itemClose == std::string::npos || itemClose > listEnd) {
            break;
        }
        if (ItemBlockHasDirectFlashiness(content, itemOpen, itemClose)) {
            seen += 1;
            if (seen == index1Based) {
                if (itemStartOut != nullptr) {
                    *itemStartOut = itemOpen;
                }
                if (itemEndOut != nullptr) {
                    *itemEndOut = itemClose;
                }
                return itemClose;
            }
        }
        pos = itemClose;
    }
    return std::string::npos;
}

size_t FindSirenListBounds(const std::string& content, size_t* listStartOut, size_t* listEndOut,
                           int* sirenCountOut) {
    size_t sirensOpen = FindExactOpeningTag(content, "Sirens");
    if (sirensOpen == std::string::npos) {
        sirensOpen = FindOpeningTagInsensitive(content, "Sirens");
    }
    if (sirensOpen == std::string::npos) {
        return std::string::npos;
    }

    const size_t sirensClose = FindClosingTag(content, "Sirens", sirensOpen);
    if (sirensClose == std::string::npos) {
        return std::string::npos;
    }

    size_t listStart = FindNestedSirenListStart(content, sirensOpen, sirensClose);
    size_t listEnd = sirensClose;
    if (listStart != std::string::npos) {
        listEnd = FindClosingTag(content, "sirens", listStart);
        if (listEnd == std::string::npos) {
            return std::string::npos;
        }
    } else {
        listStart = sirensOpen;
    }

    if (listStartOut != nullptr) {
        *listStartOut = listStart;
    }
    if (listEndOut != nullptr) {
        *listEndOut = listEnd;
    }

    const int count = CountSirenItemsInRange(content, listStart, listEnd);
    if (sirenCountOut != nullptr) {
        *sirenCountOut = count;
    }
    return listStart;
}

size_t FindNthSirenItemEnd(const std::string& content, size_t listStart, size_t listEnd,
                           int index1Based, size_t* itemStartOut, size_t* itemEndOut) {
    size_t itemStart = 0;
    size_t itemEnd = 0;
    if (FindNthSirenItemWithFlashiness(content, listStart, listEnd, index1Based, &itemStart,
                                       &itemEnd) != std::string::npos) {
        if (itemStartOut != nullptr) {
            *itemStartOut = itemStart;
        }
        if (itemEndOut != nullptr) {
            *itemEndOut = itemEnd;
        }
        return itemEnd;
    }

    if (FindSirenItemByComment(content, listStart, listEnd, index1Based, &itemStart, &itemEnd)) {
        if (itemStartOut != nullptr) {
            *itemStartOut = itemStart;
        }
        if (itemEndOut != nullptr) {
            *itemEndOut = itemEnd;
        }
        return itemEnd;
    }

    return std::string::npos;
}

bool ReplaceColorInItem(std::string* content, size_t itemStart, size_t itemEnd, uint32_t colorArgb) {
    const size_t colorOpen = FindTagInsensitive(*content, "<color", itemStart);
    if (colorOpen == std::string::npos || colorOpen >= itemEnd) {
        return false;
    }

    const size_t valuePos = FindTagInsensitive(*content, "value=\"", colorOpen);
    if (valuePos == std::string::npos || valuePos >= itemEnd) {
        return false;
    }

    const size_t valueStart = valuePos + 7;
    const size_t valueEnd = content->find('"', valueStart);
    if (valueEnd == std::string::npos || valueEnd >= itemEnd) {
        return false;
    }

    char formatted[16];
    std::snprintf(formatted, sizeof(formatted), "0x%08X", colorArgb);
    content->replace(valueStart, valueEnd - valueStart, formatted);
    return true;
}

bool ReplaceFlashinessDeltaInItem(std::string* content, size_t itemStart, size_t itemEnd,
                                  float deltaRadians) {
    const std::string itemBlock = content->substr(itemStart, itemEnd - itemStart);
    const size_t flashOpen = FindTagInsensitive(itemBlock, "<flashiness");
    if (flashOpen == std::string::npos) {
        return false;
    }

    const size_t flashClose = FindClosingTag(itemBlock, "flashiness", flashOpen);
    if (flashClose == std::string::npos) {
        return false;
    }

    std::string flashBlock = itemBlock.substr(flashOpen, flashClose - flashOpen);
    const size_t deltaPos = FindTagInsensitive(flashBlock, "<delta");
    if (deltaPos == std::string::npos) {
        return false;
    }

    const size_t valuePos = FindTagInsensitive(flashBlock, "value=\"", deltaPos);
    if (valuePos == std::string::npos) {
        return false;
    }
    const size_t valueStart = valuePos + 7;
    const size_t valueEnd = flashBlock.find('"', valueStart);
    if (valueEnd == std::string::npos) {
        return false;
    }

    char formatted[32];
    std::snprintf(formatted, sizeof(formatted), "%.8f", static_cast<double>(deltaRadians));

    flashBlock.replace(valueStart, valueEnd - valueStart, formatted);

    const size_t absFlashOpen = itemStart + flashOpen;
    const size_t absFlashClose = itemStart + flashClose;
    content->replace(absFlashOpen, absFlashClose - absFlashOpen, flashBlock);
    return true;
}

} // namespace

CarcolsEditResult CarcolsUpdateFlashinessDelta(const char* filePath, int sirenIndex1Based,
                                               float deltaRadians) {
    CarcolsEditResult result{};
    result.ok = false;
    std::snprintf(result.message, sizeof(result.message), "Invalid carcols request.");

    if (filePath == nullptr || filePath[0] == '\0') {
        std::snprintf(result.message, sizeof(result.message), "No carcols file selected.");
        return result;
    }
    if (sirenIndex1Based <= 0) {
        std::snprintf(result.message, sizeof(result.message), "Invalid siren index.");
        return result;
    }

    std::string content;
    if (!ReadWholeFile(filePath, &content)) {
        std::snprintf(result.message, sizeof(result.message), "Could not read carcols file.");
        return result;
    }

    size_t listStart = 0;
    size_t listEnd = 0;
    int sirenCount = 0;
    if (FindSirenListBounds(content, &listStart, &listEnd, &sirenCount) == std::string::npos) {
        std::snprintf(result.message, sizeof(result.message),
                      "No <Sirens> section in this file — browse to the carcols that has your "
                      "siren lights (not data/carcols.meta unless you added <Sirens> there).");
        DebugLog::Print("Carcols: %s (file: %s)", result.message, filePath);
        return result;
    }

    DebugLog::Print("Carcols: file has %d siren light(s), updating index %d (file: %s)",
                    sirenCount, sirenIndex1Based, filePath);

    size_t itemStart = 0;
    size_t itemEnd = 0;
    if (FindNthSirenItemEnd(content, listStart, listEnd, sirenIndex1Based, &itemStart,
                            &itemEnd) == std::string::npos) {
        if (sirenCount <= 0) {
            std::snprintf(result.message, sizeof(result.message),
                          "Siren %d not found — file has no siren light entries.", sirenIndex1Based);
        } else {
            std::snprintf(result.message, sizeof(result.message),
                          "Siren %d not found — file has %d siren light(s).", sirenIndex1Based,
                          sirenCount);
        }
        DebugLog::Print("Carcols: %s (file: %s)", result.message, filePath);
        return result;
    }

    if (!ReplaceFlashinessDeltaInItem(&content, itemStart, itemEnd, deltaRadians)) {
        std::snprintf(result.message, sizeof(result.message),
                      "Siren %d: flashiness delta not found.", sirenIndex1Based);
        return result;
    }

    std::string backupError;
    if (!CopyFileToBackup(filePath, &backupError)) {
        std::snprintf(result.message, sizeof(result.message), "%s", backupError.c_str());
        return result;
    }

    if (!WriteWholeFile(filePath, content)) {
        std::snprintf(result.message, sizeof(result.message), "Could not write carcols file.");
        return result;
    }

    result.ok = true;
    std::snprintf(result.message, sizeof(result.message),
                  "Updated siren %d flashiness delta to %.8f.", sirenIndex1Based, deltaRadians);
    DebugLog::Print("Carcols: %s", result.message);
    return result;
}

CarcolsEditResult CarcolsUpdateSirenColor(const char* filePath, int sirenIndex1Based,
                                          uint32_t colorArgb) {
    CarcolsEditResult result{};
    result.ok = false;
    std::snprintf(result.message, sizeof(result.message), "Invalid carcols request.");

    if (filePath == nullptr || filePath[0] == '\0') {
        std::snprintf(result.message, sizeof(result.message), "No carcols file selected.");
        return result;
    }
    if (sirenIndex1Based <= 0) {
        std::snprintf(result.message, sizeof(result.message), "Invalid siren index.");
        return result;
    }

    std::string content;
    if (!ReadWholeFile(filePath, &content)) {
        std::snprintf(result.message, sizeof(result.message), "Could not read carcols file.");
        return result;
    }

    size_t listStart = 0;
    size_t listEnd = 0;
    int sirenCount = 0;
    if (FindSirenListBounds(content, &listStart, &listEnd, &sirenCount) == std::string::npos) {
        std::snprintf(result.message, sizeof(result.message),
                      "No <Sirens> section in this file — browse to the carcols that has your "
                      "siren lights (not data/carcols.meta unless you added <Sirens> there).");
        DebugLog::Print("Carcols color: %s (file: %s)", result.message, filePath);
        return result;
    }

    DebugLog::Print("Carcols color: file has %d siren light(s), updating index %d to 0x%08X (file: %s)",
                    sirenCount, sirenIndex1Based, colorArgb, filePath);

    size_t itemStart = 0;
    size_t itemEnd = 0;
    if (FindNthSirenItemEnd(content, listStart, listEnd, sirenIndex1Based, &itemStart,
                            &itemEnd) == std::string::npos) {
        if (sirenCount <= 0) {
            std::snprintf(result.message, sizeof(result.message),
                          "Siren %d not found — file has no siren light entries.", sirenIndex1Based);
        } else {
            std::snprintf(result.message, sizeof(result.message),
                          "Siren %d not found — file has %d siren light(s).", sirenIndex1Based,
                          sirenCount);
        }
        DebugLog::Print("Carcols color: %s (file: %s)", result.message, filePath);
        return result;
    }

    if (!ReplaceColorInItem(&content, itemStart, itemEnd, colorArgb)) {
        std::snprintf(result.message, sizeof(result.message),
                      "Siren %d: <color> tag not found.", sirenIndex1Based);
        return result;
    }

    std::string backupError;
    if (!CopyFileToBackup(filePath, &backupError)) {
        std::snprintf(result.message, sizeof(result.message), "%s", backupError.c_str());
        return result;
    }

    if (!WriteWholeFile(filePath, content)) {
        std::snprintf(result.message, sizeof(result.message), "Could not write carcols file.");
        return result;
    }

    result.ok = true;
    std::snprintf(result.message, sizeof(result.message),
                  "Updated siren %d color to 0x%08X.", sirenIndex1Based, colorArgb);
    DebugLog::Print("Carcols color: %s", result.message);
    return result;
}
