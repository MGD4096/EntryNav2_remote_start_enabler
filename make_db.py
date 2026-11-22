#!/usr/bin/env python3
# SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
"""Generates everything RemoteStartEnabler needs besides the library (plain Python 3, no Pillow):

  RemoteStart.xml              the menu row (ConnectedDrive) and one screen with three lines (buttons)
  RemoteStart_ALL_Texts.zip    <lang>.txt ("id=text"), Polish for pl, English otherwise (ASCII only)
  RemoteStart_ALL_Images.zip   the row icon only (a small image DB; the big one broke images on an EntryNav2)
  src/enabler_ids.hpp          the ids above, for the app

The HMI only shows texts of the text DB, so every state of a line is a text of its own and the app switches the
line's textIdModel (updateModel(model, TextID), car-verified).
"""
import os
import struct
import zipfile
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))
FIXED_DATE = (2026, 11, 23, 0, 0, 0)

LANGS = {
    "de": "Deutsch", "en-UK": "English (UK)", "en-US": "English (US)", "es-ES": "Espanol", "es-US": "Espanol (US)",
    "fr-FR": "Francais", "fr-CA": "Francais (CA)", "it": "Italiano", "pt": "Portugues", "ru": "Russian", "pl": "Polski",
}
TITLE = "REMOTE START"

# Text ids. Polish / English. Line 0 = the remote start setting in the climate ECU, line 1 = the un-grey action and
# its result, line 2 = a fixed hint.
TEXT_TITLE = 1
TEXT_STATUS = 100      # + kStat*
TEXT_UNGREY = 200      # + kUngrey*
TEXT_HINT = 300

STATUS_TEXTS = [("Zdalny start w aucie: odczyt...", "Remote start in the car: reading..."),
                ("Zdalny start w aucie: WYLACZONY", "Remote start in the car: OFF"),
                ("Zdalny start w aucie: WLACZONY", "Remote start in the car: ON"),
                ("Zdalny start: brak w klimatyzacji", "Remote start: not in the climate unit"),
                ("Zdalny start: nieczytelny (log)", "Remote start: cannot read (see log)")]
UNGREY_TEXTS = [("Odblokuj pozycje w menu (wcisnij)", "Un-grey the menu item (press)"),
                ("Odblokowano - otworz menu klimatyzacji", "Un-greyed - open the climate menu"),
                ("Odblokowanie nieudane (log)", "Un-grey failed (see log)"),
                ("Inny firmware - nie ruszono (log)", "Different firmware - not patched (see log)"),
                ("Odblokowanie wstrzymane (log)", "Un-grey held off (see log)")]
HINT_TEXTS = ("Potem: przelacz klimatyzacje/odszranianie, wejdz Klimatyzacja > Ogrzewanie postojowe, kliknij pozycje",
              "Then: toggle AC/defrost, open Climate > Parked heating, click the item")

LINE_COUNT = 3
LINE_MODEL0, LINE_ACTION0, LINE_COMP0 = 41, 31, 50
IMG_ICON = 58001


def png(w, h, pixel):
    raw = b"".join(b"\0" + b"".join(bytes(pixel(x, y)) for x in range(w)) for y in range(h))

    def chunk(t, d):
        return struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d) & 0xffffffff)
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 6, 0, 0, 0))
            + chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b""))


def icon():
    """63x54: a key outline (remote start)."""
    def px(x, y):
        cx, cy = 22, 27
        if (x - cx) ** 2 + (y - cy) ** 2 <= 12 ** 2 and (x - cx) ** 2 + (y - cy) ** 2 >= 7 ** 2:
            return (230, 241, 251, 255)
        if 34 <= x < 54 and 24 <= y < 30:
            return (230, 241, 251, 255)
        if 48 <= x < 54 and 24 <= y < 38:
            return (230, 241, 251, 255)
        return (0, 0, 0, 0)
    return png(63, 54, px)


def texts(pl):
    t = {TEXT_TITLE: TITLE, TEXT_HINT: HINT_TEXTS[0 if pl else 1]}
    for k, pair in enumerate(STATUS_TEXTS):
        t[TEXT_STATUS + k] = pair[0 if pl else 1]
    for k, pair in enumerate(UNGREY_TEXTS):
        t[TEXT_UNGREY + k] = pair[0 if pl else 1]
    return t


def add(z, name, data):
    info = zipfile.ZipInfo(name, FIXED_DATE)
    info.compress_type = zipfile.ZIP_DEFLATED
    z.writestr(info, data)


def write_texts(path):
    with zipfile.ZipFile(path, "w") as z:
        for lang, langname in LANGS.items():
            body = "100000=%s\n" % langname
            body += "".join("%d=%s\n" % kv for kv in sorted(texts(lang == "pl").items()))
            if not body.isascii():
                raise SystemExit("texts must stay ASCII (%s)" % lang)
            add(z, lang + ".txt", body.encode("ascii"))


def xml():
    first_texts = [TEXT_STATUS, TEXT_UNGREY, TEXT_HINT]
    actions = ["      <hmiAction id=\"5\" target=\"10\"/>\n"]
    actions += ["      <raAction id=\"%d\"/>\n" % (LINE_ACTION0 + i) for i in range(LINE_COUNT)]
    models = ["      <textIdModel id=\"3\" textId=\"1\">\n        <synonyms/>\n      </textIdModel>\n",
              "      <imageIdModel id=\"4\" imageId=\"%d\"/>\n" % IMG_ICON]
    models += ["      <textIdModel id=\"%d\" textId=\"%d\">\n        <synonyms/>\n      </textIdModel>\n"
               % (LINE_MODEL0 + i, t) for i, t in enumerate(first_texts)]
    buttons = ["          <button action=\"%d\" id=\"%d\" model=\"%d\" text=\"-\"/>\n"
               % (LINE_ACTION0 + i, LINE_COMP0 + i, LINE_MODEL0 + i) for i in range(LINE_COUNT)]
    return (
        "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
        "<!-- GENERATED by make_db.py. applicationType OnlineServices: the ConnectedDrive menu (car-verified).\n"
        "     entryButtonFocusID / applicationWeight differ from GaugeApp's and CdsScan's, so all can be installed\n"
        "     side by side. hmiState 10: three lines (buttons) whose texts libRemoteStart.so sets; pressing the\n"
        "     second one un-greys the remote start item in the iDrive climate menu (in HMI RAM only). -->\n"
        "<pluginApps>\n"
        "  <pluginApp applicationType=\"OnlineServices\" applicationWeight=\"213\" entryButtonFocusID=\"32755\" "
        "insertAfterFocusID=\"2270\" insertStateID=\"20\" text=\"%s\">\n"
        "    <comment/>\n"
        "    <entryButton action=\"5\" id=\"1\" model=\"3\" imageModel=\"4\">\n      <properties/>\n    </entryButton>\n"
        "    <actions>\n%s    </actions>\n"
        "    <models>\n%s    </models>\n"
        "    <hmiStates>\n"
        "      <hmiState id=\"10\" text=\"%s\" textModel=\"3\">\n        <components>\n%s        </components>\n"
        "      </hmiState>\n"
        "    </hmiStates>\n"
        "  </pluginApp>\n"
        "</pluginApps>\n" % (TITLE, "".join(actions), "".join(models), TITLE, "".join(buttons)))


def header():
    return """// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// GENERATED by make_db.py - do not edit. Ids of RemoteStart.xml / RemoteStart_ALL_Texts.zip.
#ifndef ENABLER_IDS_HPP
#define ENABLER_IDS_HPP

namespace rse {
namespace ids {

enum {
    kTextStatus = %d,                      // + kStat*
    kTextUngrey = %d,                      // + kUngrey*
    kTextHint = %d,
    kLineCount = %d, kLineModel = %d, kLineAction = %d,   // + line (textIdModel / raAction of its button)
    kImgIcon = %d
};

enum Line { kLineStatus, kLineUngrey, kLineHint };
enum Stat { kStatReading, kStatOff, kStatOn, kStatNone, kStatUnavail };
enum Ungrey { kUngreyReady, kUngreyDone, kUngreyFailed, kUngreyMismatch, kUngreyHeld };

}  // namespace ids
}  // namespace rse

#endif
""" % (TEXT_STATUS, TEXT_UNGREY, TEXT_HINT, LINE_COUNT, LINE_MODEL0, LINE_ACTION0, IMG_ICON)


def main():
    with open(os.path.join(HERE, "RemoteStart.xml"), "w", encoding="ascii", newline="\n") as f:
        f.write(xml())
    with open(os.path.join(HERE, "src", "enabler_ids.hpp"), "w", encoding="ascii", newline="\n") as f:
        f.write(header())
    write_texts(os.path.join(HERE, "RemoteStart_ALL_Texts.zip"))
    with zipfile.ZipFile(os.path.join(HERE, "RemoteStart_ALL_Images.zip"), "w") as z:
        add(z, "%d.png" % IMG_ICON, icon())
    print("RemoteStart.xml, src/enabler_ids.hpp, RemoteStart_ALL_Texts.zip, RemoteStart_ALL_Images.zip")


if __name__ == "__main__":
    main()
