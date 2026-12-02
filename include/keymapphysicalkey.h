#ifndef KEYMAPPHYSICALKEY_H
#define KEYMAPPHYSICALKEY_H

#include <QKeyEvent>

namespace qsc
{
inline int physicalKey(const QKeyEvent &event)
{
#ifdef Q_OS_WIN
    // Windows set-1 scan codes in US keyboard order, independent of the active input language.
    const quint32 scan = event.nativeScanCode();
    constexpr char positions[] = "\0\0" "1234567890-=" "\0\0"
        "QWERTYUIOP[]" "\0\0" "ASDFGHJKL;'\x60" "\0" "\\ZXCVBNM,./";
    if (scan < sizeof(positions) - 1 && positions[scan] != '\0') {
        return positions[scan];
    }
#endif
    return event.key();
}
}

#endif
