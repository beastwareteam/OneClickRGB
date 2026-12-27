/**
 * OneClickRGBMess - das Messwerkzeug von OneClickRGB
 *
 * Alle Schalter, die Hardware untersuchen statt sie zu benutzen: auslesen,
 * Modi durchprobieren, Zonen bestimmen, Leuchttests. Kein Fenster, ein Schalter
 * je Lauf, Berichte unter %APPDATA%\OneClickRGB\docs. --dry-run laesst jeden
 * Schreibvorgang aus.
 *
 * Rueckgabe: 0 gemessen, 2 Aufruf unbrauchbar, 3 eine andere Messung laeuft.
 */

#define _CRT_SECURE_NO_WARNINGS
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN

#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include <objbase.h>
#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
#include <nlohmann/json.hpp>
#include "kern/geraete.h"
#include "version.h"
#include "cli_args.h"
#include "power_manager.h"
#include "mess/audio_probe.h"

using json = nlohmann::json;

static RGBConfig  einstellungen;
static Lichtstand stand;
static Geraete    geraete(einstellungen, nullptr, nullptr);

static void LadeEinstellungen() {
    einstellungen.Load(RGBConfig::Quelle());
    stand = LichtstandAus(einstellungen);
    einstellungen.edgeMode = stand.edgeMode;
}

//=============================================================================
// PROBE INSTANCE LOCK
//
// Every probe drives the keyboard over HID and reads its own writes back. That
// only proves something while this process is the ONLY one touching the device:
// g_geraete.io serialises threads inside one process and is worth
// nothing across two of them. EVisionQuery writes a report and then reads
// whatever answer arrives next - with a second process on the same collection,
// that answer may belong to the other one's request.
//
// This is not hypothetical. On 2026-08-17 a --rendercheck=edge and a
// --rendercheck=kb ran at the same time. The two runs interleaved their reports
// into one file, each read back traffic the other had caused, one of them
// "successfully" read the keyboard block as 18 zero bytes - and then restored
// those zeros into flash. The keyboard went dark while every single line of the
// report said "verified". A read-back is only evidence under exclusivity.
//
// So: one hardware probe at a time. A second one refuses to start instead of
// producing a report that looks like a measurement. Acquired AFTER the
// --dry-run bail-outs, because a dry run touches nothing and two of them may
// overlap freely (check_dryrun_flags.ps1 relies on that).
//=============================================================================

static HANDLE g_probeLock = nullptr;

static bool AcquireProbeLock() {
    g_probeLock = CreateMutexW(nullptr, TRUE, L"Local\\OneClickRGB_HidProbe");
    if (!g_probeLock) return false;
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        CloseHandle(g_probeLock);
        g_probeLock = nullptr;
        return false;
    }
    return true;
}

static void ReleaseProbeLock() {
    if (!g_probeLock) return;
    ReleaseMutex(g_probeLock);
    CloseHandle(g_probeLock);
    g_probeLock = nullptr;
}

// Writes the standard refusal into a probe's own report file and logs it, so a
// blocked run leaves the same paper trail as any other refusal instead of an
// empty or, worse, a stale report from an earlier run.
static int ProbeLockBusy(const std::wstring& reportPath, const char* tag) {
    FILE* fp = _wfopen(reportPath.c_str(), L"w");
    if (fp) {
        fprintf(fp, "OneClickRGB probe\n"
                    "ABORTED: another OneClickRGB instance is already talking to the\n"
                    "device. Nothing was written and nothing was measured.\n\n"
                    "Two processes on the same HID collection read each other's\n"
                    "answers, so every read-back stops being evidence. Close the other\n"
                    "instance (GUI or probe) and run this again.\n");
        fclose(fp);
    }
    char dbg[192];
    snprintf(dbg, sizeof(dbg),
             "[%s] refused - another instance holds the probe lock; nothing was written", tag);
    LogDebug(dbg);
    return 3;
}

#include "mess/hardware_probe.h"

int WINAPI WinMain(HINSTANCE, HINSTANCE, LPSTR lpCmdLine, int) {
    // Command line flags - parsed before ANY device branch below.
    //
    // These used to be read further down, after --probe, --identify, --kbdump,
    // --kbtest, --kbmode* and --mouse-zones-test had already executed and
    // returned. g_state.dryRun was therefore still false while those branches
    // ran: "--dry-run --kbmode-sweep" wrote 21 mode bytes into the keyboard's
    // flash, and "--dry-run --kbtest=lock" set the Win-lock flag for real.
    // The guard only ever protected the GUI apply path it was declared next to.
    geraete.trockenlauf = (strstr(lpCmdLine, "--dry-run") != nullptr);
    if (geraete.trockenlauf) LogDebug("[dry-run] active - no device writes will be sent");

    // =========================================================
    // PHASE 0 DIAGNOSTIC PROBE: --probe / --probe-interactive
    // Headless, read-mostly hardware capability dump. Must run before any
    // GUI/auto-apply so it does not perturb device state. Writes
    // docs/probe_results_<ts>.json + docs/Hardware_Capability_Report.md.
    // =========================================================
    if (strstr(lpCmdLine, "--probe")) {
        bool interactive = (strstr(lpCmdLine, "--probe-interactive") != nullptr);
        return probe::RunHardwareProbe(interactive);
    }

    // Headless zone Identify (verify zoneBit -> physical mapping):
    //   --identify=mouse:<zoneIndex 0..7>
    {
        const char* idArg = strstr(lpCmdLine, "--identify=");
        if (idArg) {
            const char* spec = idArg + strlen("--identify=");
            LadeEinstellungen();  // loads einstellungen.mouseZones (with migration)
            if (strncmp(spec, "mouse:", 6) == 0)
                geraete.IdentifyMouseZone(atoi(spec + 6), 3000);
            return 0;
        }
    }

    // --kbdump : read-only hex dump of the on-board config memory to
    // %APPDATA%\OneClickRGB\docs\kbdump.txt. Pure reads - command 0x05 only, no
    // 0x06 writes anywhere in this path.
    //
    //   --kbdump                     dump 0x000..0x3FF (unchanged default)
    //   --kbdump --kbdump-range=lo-hi   dump exactly that range
    //
    // Why the range exists. The window was hardcoded to 0x400 bytes, and the
    // per-key colour table starts at 0x2C0: if it holds one triple per matrix
    // position it ends at 0x43A, so the last 58 bytes of the thing this dump is
    // meant to decode have never been read. Worse, the dump *looks* complete -
    // it just stops. The 16-byte pattern that appears from 0x2F0 onwards is the
    // other half of the same question, and neither half can be settled by
    // reading the same 0x400 bytes again.
    //
    // The range is deliberately not clamped to some assumed memory size. Where
    // the config memory ends is one of the things being measured; the read stops
    // where the device stops answering and the report says at which offset that
    // was, which is a finding rather than a guess.
    if (cli::Find(lpCmdLine, "--kbdump").present ||
        cli::Find(lpCmdLine, "--kbdump-range").present) {
        const std::wstring dumpPath = GetAppDataPath() + L"\\docs\\kbdump.txt";
        std::wstring dir = GetAppDataPath() + L"\\docs";
        SHCreateDirectoryExW(NULL, dir.c_str(), NULL);

        uint16_t dumpLo = 0x0000, dumpHi = 0x03FF;
        const cli::Flag rangeArg = cli::Find(lpCmdLine, "--kbdump-range");
        if (rangeArg.present) {
            if (!rangeArg.hasValue || !cli::ParseRange16(rangeArg.value, dumpLo, dumpHi)) {
                FILE* fe = _wfopen(dumpPath.c_str(), L"w");
                if (fe) {
                    fprintf(fe, "EVision GK650 config memory dump\n"
                                "ERROR: --kbdump-range needs <lo>-<hi>, both 0..0xFFFF and\n"
                                "lo <= hi (e.g. --kbdump-range=0x2C0-0x4FF). Nothing was read.\n");
                    fclose(fe);
                }
                LogDebug("[kbdump] --kbdump-range: invalid range - nothing was read");
                return 2;
            }
        }

        // A dump taken while another instance writes is not a reference state -
        // and this dump is exactly what the collateral checks compare against.
        if (!AcquireProbeLock()) return ProbeLockBusy(dumpPath, "kbdump");
        hid_init();
        hid_device* dev = nullptr;
        struct hid_device_info* devs = hid_enumerate(Devices::EVISION_VID, Devices::EVISION_PID);
        for (auto* c = devs; c; c = c->next)
            if (c->usage_page == Devices::EVISION_USAGE_PAGE) { dev = hid_open_path(c->path); break; }
        hid_free_enumeration(devs);
        int rc = 0;
        if (dev) {
            EVisionQuery(dev, 0x01, 0, nullptr, 0, nullptr); Sleep(20);
            uint8_t prof = 0;
            EVisionQuery(dev, 0x05, 0x00, nullptr, 1, &prof);

            FILE* fp = _wfopen(dumpPath.c_str(), L"w");
            if (fp) {
                fprintf(fp, "EVision GK650 config memory dump\nactiveProfile=%d\n", (int)prof);
                fprintf(fp, "range=0x%04X-0x%04X\n\n", (unsigned)dumpLo, (unsigned)dumpHi);

                // Line by line rather than one big ReadEVisionConfig call: the
                // per-line rr= column is what kbdump_diff.ps1 uses to tell a
                // failed read apart from sixteen bytes that really are zero.
                for (int off = dumpLo; off <= (int)dumpHi; off += 16) {
                    const int want = ((int)dumpHi - off + 1) > 16 ? 16 : ((int)dumpHi - off + 1);
                    uint8_t buf[16] = {0};
                    int rr = 0;
                    ReadEVisionConfig(dev, (uint16_t)off, (uint16_t)(off + want - 1), buf, &rr);
                    fprintf(fp, "%04X: ", off);
                    for (int i = 0; i < 16; i++) {
                        if (i < want) fprintf(fp, "%02X ", buf[i]);
                        else          fprintf(fp, "   ");
                    }
                    fprintf(fp, "  rr=%d\n", rr);
                    if (rr < 0) {
                        // Where the device stops answering is a measurement, so
                        // it is named instead of being left as a silent tail of
                        // zeros. The old loop only broke past 0x100 and filled
                        // everything before that with buffer zeros.
                        fprintf(fp, "\nread refused at 0x%04X (rr=%d) - the config memory does not\n"
                                    "extend this far, or the device stopped answering. Nothing past\n"
                                    "this offset was read; treat it as unknown, not as zero.\n",
                                (unsigned)off, rr);
                        break;
                    }
                }
                fclose(fp);
            }
            EVisionQuery(dev, 0x02, 0, nullptr, 0, nullptr);
            hid_close(dev);
        } else {
            FILE* fe = _wfopen(dumpPath.c_str(), L"w");
            if (fe) {
                fprintf(fe, "EVision GK650 config memory dump\n"
                            "ERROR: keyboard not found - nothing was read.\n");
                fclose(fe);
            }
            LogDebug("[kbdump] keyboard not found - nothing was read");
            rc = 1;
        }
        hid_exit();
        ReleaseProbeLock();
        return rc;
    }

    // --keyidentify=<off>[,<off>...] : which key does a colour-table offset drive?
    //
    // The mapping "matrix slot -> colour triple at 0x2C0 + slot*3" is an
    // inference from a dump, not a measurement. This probe turns it into one, the
    // same way IdentifyMouseZone does for the mouse: set exactly ONE triple to
    // white, name the key the model predicts for that offset, and ask whether
    // that is the key which lit up. Then restore, verified.
    //
    // Sampling is the point - first column, last column, a couple of row changes.
    // If the predictions hold at the edges and at the wrap-around between two
    // columns, the order holds everywhere; if they do not, that is worth more
    // than a confirmation, and it costs the same six dialogs.
    //
    // Deviation from a plain OK/Cancel: the dialog is Yes/No/Cancel, because
    // "the user dismissed it" must not be recorded as "no". That distinction is
    // load-bearing everywhere else in this file (rule 1) and there is no reason
    // for this probe to be the exception. When the answer is "no", the report
    // asks for the key that really lit - a free-text answer a MessageBox cannot
    // collect, and a wrong guess written into the report would be worse than a
    // gap.
    //
    // Rule 2: the only bytes written are three at a time inside
    // [0x2C0, 0x43A) - the extent docs/Keyboard_Protocol.md section 5 item 5
    // documents for the colour table - and every one of them is put back before
    // the probe returns.
    {
        const cli::Flag idFlag = cli::Find(lpCmdLine, "--keyidentify");
        if (idFlag.present) {
            std::wstring dir = GetAppDataPath() + L"\\docs";
            SHCreateDirectoryExW(NULL, dir.c_str(), NULL);
            const std::wstring reportPath = dir + L"\\keyidentify.txt";

            std::vector<uint16_t> offsets;
            bool argOk = idFlag.hasValue && cli::ParseOffsetList(idFlag.value, offsets, 64);
            uint16_t badOff = 0;
            if (argOk) {
                for (uint16_t o : offsets) {
                    if (!kblayout::IsKeyColorOffset(o)) { argOk = false; badOff = o; break; }
                }
            }
            if (!argOk) {
                FILE* fe = _wfopen(reportPath.c_str(), L"w");
                if (fe) {
                    fprintf(fe, "EVision GK650 per-key identify\n"
                                "ERROR: --keyidentify needs one or more colour-table offsets,\n"
                                "comma separated, each inside 0x%04X..0x%04X and a multiple of %d\n"
                                "bytes from the base (e.g. --keyidentify=0x2C0,0x2C3).\n"
                                "Nothing was written.\n",
                            (unsigned)kblayout::KEYCOLOR_BASE,
                            (unsigned)(kblayout::KEYCOLOR_REGION_END - 1),
                            kblayout::KEYCOLOR_STRIDE);
                    if (badOff) fprintf(fe, "First offending value: 0x%04X\n", (unsigned)badOff);
                    fclose(fe);
                }
                LogDebug("[keyidentify] invalid or missing offset list - nothing was written");
                return 2;
            }

            // Before the first dialog, so an unattended check_dryrun_flags run
            // cannot hang on a MessageBox waiting for a click.
            if (geraete.trockenlauf) {
                FILE* fe = _wfopen(reportPath.c_str(), L"w");
                if (fe) {
                    fprintf(fe, "EVision GK650 per-key identify\n"
                                "DRY RUN - nothing was written and no question was asked.\n"
                                "Run without --dry-run to probe the hardware.\n");
                    fclose(fe);
                }
                LogDebug("[dry-run] --keyidentify skipped - would write colour triples and open dialogs");
                return 0;
            }

            if (!AcquireProbeLock()) return ProbeLockBusy(reportPath, "keyidentify");

            hid_init();
            bool colorsComplete = false;
            int  colorBytes = 0;
            const std::vector<kblayout::Key> keys =
                ReadKeyLayoutStandalone(&colorsComplete, &colorBytes);

            FILE* fp = _wfopen(reportPath.c_str(), L"w");
            int  rc = 0;
            if (fp) {
                fprintf(fp, "EVision GK650 per-key identify\n");
                fprintf(fp, "layout read from the device: %d assigned matrix positions\n",
                        (int)keys.size());
                fprintf(fp, "colour table 0x%04X..0x%04X: %d of %d bytes readable%s\n",
                        (unsigned)kblayout::KEYCOLOR_BASE, (unsigned)(kblayout::KEYCOLOR_REGION_END - 1),
                        colorBytes,
                        (int)kblayout::KEYCOLOR_REGION_END - (int)kblayout::KEYCOLOR_BASE,
                        colorsComplete ? "" : "   <- SHORT, the assumed extent is not all readable");
                fprintf(fp, "\nOne triple is set to white at a time and restored right after the\n"
                            "question. 'predicted' is what the model derived from the remap table\n"
                            "expects at that offset; 'answer' is what a human saw. A dismissed\n"
                            "dialog is recorded as unanswered - never as no.\n\n");
                fprintf(fp, "  offset  slot(col,row)  predicted      written   answer\n");
                fprintf(fp, "  ------  -------------  -------------  --------  ------------\n");
                fflush(fp);
            }

            bool aborted = false;
            int  confirmed = 0, contradicted = 0;

            for (size_t i = 0; i < offsets.size() && !aborted; i++) {
                const uint16_t off = offsets[i];
                int col = -1, row = -1;
                const bool haveSlot = kblayout::KeyColorOffsetToSlot(off, col, row);
                const kblayout::Key* pred = PredictKeyForColorOffset(keys, off);
                // Three distinct cases, and they must not read alike in the
                // report: a key the model names, a matrix hole, and an offset
                // past the matrix altogether. The last one is the interesting
                // one - the region holds two more triples than the matrix has
                // slots (docs 5.5), and whatever lights up there is the answer
                // to what the extra triples are.
                const char* predName = pred      ? pred->label.c_str()
                                     : haveSlot  ? "(matrix hole)"
                                                 : "(past matrix)";
                char slotText[16];
                if (haveSlot) snprintf(slotText, sizeof(slotText), "(%2d,%d)", col, row);
                else          snprintf(slotText, sizeof(slotText), "( --,-)");

                std::vector<uint8_t> before;
                if (SnapshotEVisionRange(off, kblayout::KEYCOLOR_STRIDE, before)
                        != kblayout::KEYCOLOR_STRIDE) {
                    if (fp) fprintf(fp, "  0x%04X  %-13s  %-13s  SNAPSHOT FAILED - skipped\n",
                                    (unsigned)off, slotText, predName);
                    rc = 1;
                    continue;
                }

                const uint8_t white[3] = {0xFF, 0xFF, 0xFF};
                const bool written = geraete.WriteEVisionRangeVerified(off, white, 3);
                if (!written) rc = 1;

                wchar_t wpred[64] = {0};
                MultiByteToWideChar(CP_ACP, 0, predName, -1, wpred, 64);
                wchar_t wslot[32] = {0};
                MultiByteToWideChar(CP_ACP, 0, slotText, -1, wslot, 32);
                wchar_t msg[640];
                swprintf(msg, 640,
                         L"Offset 0x%04X, Matrixplatz %s steht jetzt auf WEISS.\n\n"
                         L"Erwartet wird die Taste: %s\n\n"
                         L"Leuchtet genau diese Taste weiss?\n\n"
                         L"Nein = eine andere (oder keine) Taste - bitte anschliessend im\n"
                         L"Report notieren, welche es war.\n"
                         L"Abbrechen beendet den Durchlauf und stellt alles wieder her.",
                         (unsigned)off, wslot, wpred);
                const int res = MessageBoxW(NULL, msg, L"OneClickRGB Tasten-Identify",
                                            MB_YESNOCANCEL | MB_ICONQUESTION |
                                            MB_SETFOREGROUND | MB_TOPMOST);

                const char* answer = "unbeantwortet";
                if      (res == IDYES) { answer = "ja";   confirmed++; }
                else if (res == IDNO)  { answer = "nein"; contradicted++; }
                else                   { aborted = true; }

                // Restored whether or not the question was answered, and whether
                // or not the write verified: a probe leaves the device the way it
                // found it, especially when it failed.
                const bool restored = geraete.WriteEVisionRangeVerified(off, before.data(), 3);
                if (!restored) rc = 1;

                if (fp) {
                    fprintf(fp, "  0x%04X  %-13s  %-13s  %-8s  %s%s\n",
                            (unsigned)off, slotText, predName,
                            written ? "verified" : "NO",
                            answer,
                            restored ? "" : "   <- RESTORE FAILED");
                    fprintf(fp, "          restored to %02X %02X %02X -> %s\n",
                            before[0], before[1], before[2], restored ? "verified" : "FAILED");
                    fflush(fp);
                }
            }

            if (fp) {
                if (aborted) {
                    rc = 2;
                    fprintf(fp, "\nABGEBROCHEN - die restlichen Offsets wurden nicht gestellt.\n"
                                "Der Report ist unvollstaendig und belegt nichts ueber sie.\n");
                } else if (confirmed > 0 && contradicted == 0) {
                    fprintf(fp, "\nVERDICT: %d von %d Stichproben bestaetigt, keine widerlegt.\n"
                                "Die aus der Remap-Tabelle abgeleitete Reihenfolge haelt an den\n"
                                "geprueften Stellen. Erst damit darf 0x2C0+ in\n"
                                "docs/Keyboard_Protocol.md von [MED] auf [HIGH] gehen - und nur\n"
                                "fuer die geprueften Offsets.\n", confirmed, (int)offsets.size());
                } else if (contradicted > 0) {
                    fprintf(fp, "\nVERDICT: %d Stichprobe(n) widersprechen der Vorhersage.\n"
                                "Das ist das wertvollere Ergebnis: die Reihenfolge slot -> Triple\n"
                                "ist so nicht richtig. Welche Taste stattdessen leuchtete, gehoert\n"
                                "hier hinein, bevor irgendein UI diese Zuordnung benutzt.\n",
                            contradicted);
                } else {
                    fprintf(fp, "\nVERDICT: keine einzige Frage wurde mit ja oder nein beantwortet -\n"
                                "es liegt keine Messung vor.\n");
                }
                fclose(fp);
            }

            hid_exit();
            ReleaseProbeLock();
            {
                char done[224];
                snprintf(done, sizeof(done),
                         "[keyidentify] rc=%d ja=%d nein=%d - report: "
                         "%%APPDATA%%\\OneClickRGB\\docs\\keyidentify.txt",
                         rc, confirmed, contradicted);
                LogDebug(done);
            }
            return rc;
        }
    }

    // --keypattern[=restore] : stage 3's test pattern.
    //
    // Finding the mode byte that makes the firmware render the per-key table
    // needs something in that table that is unmistakably per-key. A single
    // colour cannot show it - it looks exactly like the global colour, which is
    // how "the app already fills it" went unnoticed in the first place. So this
    // writes alternating red/blue over the assigned matrix positions and leaves
    // it there, and the mode walk (--kbmode-only=... --ask=perkey --confirm)
    // then has a question with a visible answer: are different keys different
    // colours, yes or no.
    //
    //   --keypattern           write the pattern, keep it, save what it replaced
    //   --keypattern=restore   write the saved bytes back, verified
    //
    // The backup is a file rather than an in-process snapshot because the two
    // halves are separate runs: the pattern has to survive while a different
    // process walks the mode bytes. Without the file, "restore" would have
    // nothing to restore to, and the table would keep the probe's pattern
    // forever - the exact failure the edge sweep had before it learned to roll
    // back.
    {
        const cli::Flag patFlag = cli::Find(lpCmdLine, "--keypattern");
        if (patFlag.present) {
            std::wstring dir = GetAppDataPath() + L"\\docs";
            SHCreateDirectoryExW(NULL, dir.c_str(), NULL);
            const std::wstring reportPath = dir + L"\\keypattern.txt";
            const std::wstring backupPath = dir + L"\\keycolor_backup.bin";

            const bool restore = patFlag.hasValue && patFlag.value == "restore";
            if (patFlag.hasValue && !restore) {
                FILE* fe = _wfopen(reportPath.c_str(), L"w");
                if (fe) {
                    fprintf(fe, "EVision GK650 per-key test pattern\n"
                                "ERROR: --keypattern takes no value, or the value 'restore'.\n"
                                "Nothing was written.\n");
                    fclose(fe);
                }
                LogDebug("[keypattern] unknown value - nothing was written");
                return 2;
            }

            if (geraete.trockenlauf) {
                FILE* fe = _wfopen(reportPath.c_str(), L"w");
                if (fe) {
                    fprintf(fe, "EVision GK650 per-key test pattern\n"
                                "DRY RUN - no write was sent and no value was read.\n"
                                "Run without --dry-run to probe the hardware.\n");
                    fclose(fe);
                }
                LogDebug("[dry-run] --keypattern skipped - would write the per-key colour table");
                return 0;
            }

            if (!AcquireProbeLock()) return ProbeLockBusy(reportPath, "keypattern");

            hid_init();
            const int tableLen = (int)kblayout::KEYCOLOR_REGION_END - (int)kblayout::KEYCOLOR_BASE;
            int rc = 0;
            FILE* fp = _wfopen(reportPath.c_str(), L"w");

            if (restore) {
                std::vector<uint8_t> saved;
                FILE* bf = _wfopen(backupPath.c_str(), L"rb");
                if (bf) {
                    saved.resize((size_t)tableLen, 0);
                    const size_t got = fread(saved.data(), 1, (size_t)tableLen, bf);
                    fclose(bf);
                    saved.resize(got);
                }
                if (saved.empty()) {
                    if (fp) fprintf(fp, "EVision GK650 per-key test pattern\n"
                                        "ERROR: no backup at %%APPDATA%%\\OneClickRGB\\docs\\"
                                        "keycolor_backup.bin - nothing to restore, nothing written.\n");
                    if (fp) fclose(fp);
                    hid_exit();
                    ReleaseProbeLock();
                    LogDebug("[keypattern] restore: no backup file - nothing was written");
                    return 2;
                }
                int bad = -1;
                const bool ok = geraete.WriteEVisionRangeVerified(kblayout::KEYCOLOR_BASE,
                                                          saved.data(), (int)saved.size(), &bad);
                if (!ok) rc = 1;
                if (fp) {
                    fprintf(fp, "EVision GK650 per-key test pattern - RESTORE\n");
                    fprintf(fp, "wrote %d bytes back to 0x%04X -> %s\n",
                            (int)saved.size(), (unsigned)kblayout::KEYCOLOR_BASE,
                            ok ? "verified" : "FAILED (read-back differs)");
                    if (!ok && bad >= 0)
                        fprintf(fp, "first mismatch at 0x%04X\n", (unsigned)bad);
                }
            } else {
                bool colorsComplete = false;
                int  colorBytes = 0;
                const std::vector<kblayout::Key> keys =
                    ReadKeyLayoutStandalone(&colorsComplete, &colorBytes);

                std::vector<uint8_t> table;
                const int stableBytes =
                    SnapshotEVisionRange(kblayout::KEYCOLOR_BASE, tableLen, table);

                if (fp) {
                    fprintf(fp, "EVision GK650 per-key test pattern\n");
                    fprintf(fp, "layout: %d assigned matrix positions\n", (int)keys.size());
                    fprintf(fp, "colour table 0x%04X..0x%04X: %d of %d bytes readable, "
                                "%d stable across two reads\n",
                            (unsigned)kblayout::KEYCOLOR_BASE,
                            (unsigned)(kblayout::KEYCOLOR_REGION_END - 1), colorBytes, tableLen,
                            stableBytes);
                    if (stableBytes > 0 && stableBytes < tableLen)
                        fprintf(fp, "NOTE: the device answered for %d bytes, not the %d the matrix\n"
                                    "size predicts. Only the readable part is touched, and that\n"
                                    "shortfall is itself a measurement - record it in section 5.\n",
                                stableBytes, tableLen);
                }

                if (stableBytes <= 0 || keys.empty()) {
                    if (fp) fprintf(fp, "\nERROR: could not take a stable snapshot of the table (or the\n"
                                        "layout could not be read). Nothing was written - a pattern\n"
                                        "without a restore point is how a table stays patterned.\n");
                    if (fp) fclose(fp);
                    hid_exit();
                    ReleaseProbeLock();
                    LogDebug("[keypattern] no snapshot or no layout - nothing was written");
                    return 1;
                }

                // Save first, write second. The other order loses the original
                // colours if the process dies between the two.
                FILE* bf = _wfopen(backupPath.c_str(), L"wb");
                if (bf) { fwrite(table.data(), 1, table.size(), bf); fclose(bf); }
                else {
                    if (fp) fprintf(fp, "\nERROR: could not write the backup file - nothing written.\n");
                    if (fp) fclose(fp);
                    hid_exit();
                    ReleaseProbeLock();
                    LogDebug("[keypattern] backup file could not be written - nothing was written");
                    return 1;
                }

                // Read-modify-write: only the triples of assigned positions are
                // touched, everything else keeps the bytes the snapshot found
                // (rule 3). Alternating by slot index, so neighbouring keys
                // differ in every direction of the matrix.
                std::vector<uint8_t> patterned = table;
                int painted = 0;
                for (const kblayout::Key& k : keys) {
                    const int idx = (int)k.colorOffset - (int)kblayout::KEYCOLOR_BASE;
                    if (idx < 0 || idx + 2 >= (int)patterned.size()) continue;
                    const bool red = ((kblayout::SlotIndex(k.col, k.row) % 2) == 0);
                    patterned[(size_t)idx + 0] = red ? 0xFF : 0x00;
                    patterned[(size_t)idx + 1] = 0x00;
                    patterned[(size_t)idx + 2] = red ? 0x00 : 0xFF;
                    painted++;
                }

                int bad = -1;
                const bool ok = geraete.WriteEVisionRangeVerified(kblayout::KEYCOLOR_BASE,
                                                          patterned.data(),
                                                          (int)patterned.size(), &bad);
                if (!ok) rc = 1;
                if (fp) {
                    fprintf(fp, "\npattern: %d keys alternating red/blue, %d bytes written to 0x%04X\n",
                            painted, (int)patterned.size(), (unsigned)kblayout::KEYCOLOR_BASE);
                    fprintf(fp, "read-back: %s\n", ok ? "verified" : "FAILED (read-back differs)");
                    if (!ok && bad >= 0)
                        fprintf(fp, "first mismatch at 0x%04X - the table is shorter than assumed,\n"
                                    "or this region is not writable. That is a finding: note it in\n"
                                    "docs/Keyboard_Protocol.md section 5 item 5.\n", (unsigned)bad);
                    fprintf(fp, "backup of the previous %d bytes: "
                                "%%APPDATA%%\\OneClickRGB\\docs\\keycolor_backup.bin\n"
                                "Put it back with --keypattern=restore.\n", (int)table.size());
                    fprintf(fp, "\nThe pattern is stored. Whether it is RENDERED is the next\n"
                                "question - walk the non-animating mode candidates with\n"
                                "  --kbmode-only=0x00,0x04,0x09,0x13,0x14 --ask=perkey --confirm\n"
                                "and answer per step whether different keys show different colours.\n");
                }
            }

            if (fp) fclose(fp);
            hid_exit();
            ReleaseProbeLock();
            {
                char done[224];
                snprintf(done, sizeof(done),
                         "[keypattern] %s rc=%d - report: "
                         "%%APPDATA%%\\OneClickRGB\\docs\\keypattern.txt",
                         restore ? "restore" : "apply", rc);
                LogDebug(done);
            }
            return rc;
        }
    }

    // Keyboard Win-lock isolation test (no writes, just session commands):
    //   --kbtest=begin   send 0x01 begin-configure only
    //   --kbtest=end     send 0x02 end-configure only
    //   --kbtest=cycle   send 0x01 then 0x02
    // Lets us pinpoint which command locks/unlocks the Win key.
    {
        const char* kbt = strstr(lpCmdLine, "--kbtest=");
        if (kbt) {
            const char* what = kbt + strlen("--kbtest=");
            if (geraete.trockenlauf) {
                LogDebug("[dry-run] --kbtest skipped - it sends session commands "
                         "and (lock/unlock) a real flag write");
                return 0;
            }
            hid_init();
            hid_device* dev = nullptr;
            struct hid_device_info* devs = hid_enumerate(Devices::EVISION_VID, Devices::EVISION_PID);
            for (auto* c = devs; c; c = c->next)
                if (c->usage_page == Devices::EVISION_USAGE_PAGE) { dev = hid_open_path(c->path); break; }
            hid_free_enumeration(devs);
            if (dev) {
                if      (strncmp(what, "begin", 5) == 0) { EVisionQuery(dev, 0x01, 0, nullptr, 0, nullptr); }
                else if (strncmp(what, "end",   3) == 0) { EVisionQuery(dev, 0x02, 0, nullptr, 0, nullptr); }
                else if (strncmp(what, "cycle", 5) == 0) { EVisionQuery(dev, 0x01, 0, nullptr, 0, nullptr); Sleep(50); EVisionQuery(dev, 0x02, 0, nullptr, 0, nullptr); }
                else if (strncmp(what, "unlock", 6) == 0 || strncmp(what, "lock", 4) == 0) {
                    // Controlled, reversible test: set/clear the per-profile flag at
                    // profile_base+0x2E (win-lock/game-mode candidate). unlock->0x00, lock->0x01.
                    uint8_t val = (strncmp(what, "lock", 4) == 0 && strncmp(what, "unlock", 6) != 0) ? 0x01 : 0x00;
                    EVisionQuery(dev, 0x01, 0, nullptr, 0, nullptr); Sleep(20);
                    uint8_t p = 0; EVisionQuery(dev, 0x05, 0x00, nullptr, 1, &p); if (p > 2) p = 0;
                    uint16_t off = (uint16_t)(p * 0x40 + 0x2E);
                    uint8_t before = 0xFF, after = 0xFF;
                    EVisionQuery(dev, 0x05, off, nullptr, 1, &before);
                    int wr = EVisionQuery(dev, 0x06, off, &val, 1, nullptr); Sleep(10);
                    EVisionQuery(dev, 0x05, off, nullptr, 1, &after);
                    EVisionQuery(dev, 0x02, 0, nullptr, 0, nullptr);
                    // Absolute path next to config.json. A relative "docs" only
                    // resolved when the exe happened to be started from the repo
                    // root; everywhere else SHCreateDirectoryEx rejected it and
                    // the fopen failed, so the test silently produced no report
                    // even though the unlock write itself had gone through.
                    std::wstring dir = GetAppDataPath() + L"\\docs";
                    SHCreateDirectoryExW(NULL, dir.c_str(), NULL);
                    std::wstring rep = dir + L"\\kbtest_unlock.txt";
                    FILE* fp = _wfopen(rep.c_str(), L"w");
                    if (fp) { fprintf(fp, "profile=%d off=0x%02X val=0x%02X before=0x%02X writeRes=%d after=0x%02X\n",
                                      p, off, val, before, wr, after); fclose(fp); }
                }
                hid_close(dev);
            }
            hid_exit();
            return 0;
        }
    }

    // Live keyboard-mode probe - resolves open item 4 in docs/Keyboard_Protocol.md
    // ("confirm which KB_MODE_* values actually animate"). Only 0x06 = STATIC was
    // ever cross-validated against the hardware; every other entry in
    // KB_MODE_TABLE is an unverified guess, which is why picking Breathing in the
    // UI can leave the keyboard exactly as it was.
    //
    // The probe deliberately drives the production path (SetEVisionKeyboard) so
    // it tests what the app really sends, and it reports the read-back from the
    // device - never the value we asked for (CLAUDE.md rule 1).
    //
    //   --kbmode=<n>          write one mode (decimal or 0x-hex), verify, exit
    //   --kbmode-sweep[=sec]  walk 0x00..0x14, hold each <sec> (default 5)
    //
    // Report: %APPDATA%\OneClickRGB\docs\kbmode_probe.txt
    //
    // Flags are matched as whole tokens via cli::Find, not with strstr over the
    // command line. Two things that used to go wrong: anything merely starting
    // with the flag name ("--kbmode-sweep5" with the '=' left out) began a
    // 21-step sweep of writes into the keyboard's flash at the default hold time,
    // and giving both flags at once ran the sweep without mentioning that
    // --kbmode had been ignored - the sweep was simply tested first.
    {
        const cli::Flag sweepArg   = cli::Find(lpCmdLine, "--kbmode-sweep");
        const cli::Flag singleArg  = cli::Find(lpCmdLine, "--kbmode");
        const cli::Flag confirmArg = cli::Find(lpCmdLine, "--confirm");
        const cli::Flag onlyArg    = cli::Find(lpCmdLine, "--kbmode-only");
        const cli::Flag askArg     = cli::Find(lpCmdLine, "--ask");
        const cli::Flag colorArg   = cli::Find(lpCmdLine, "--kbcolor");
        if (cli::CountPresent({&sweepArg, &singleArg}) > 1) {
            LogDebug("[kbmode] --kbmode and --kbmode-sweep are mutually exclusive - nothing was written");
            return 2;
        }

        // --kbmode-only restricts the walk, so it only means anything together
        // with the walk. Ignoring it silently would run all 21 modes while the
        // user believes five were tested - the report would then look like a
        // measurement of something nobody asked for.
        if (onlyArg.present && !sweepArg.present) {
            LogDebug("[kbmode] --kbmode-only only applies to --kbmode-sweep - nothing was written");
            return 2;
        }

        // --kbcolor overrides the colour this probe writes, for exactly one
        // purpose: the differential dump that locates the per-key colour table.
        // Write colour A, dump, write colour B, dump - the bytes that moved with
        // the colour ARE the table, and its extent, stride and order fall out of
        // the diff instead of being inferred from a pattern. Refused on its own
        // for the same reason as --kbmode-only: a modifier that modifies nothing
        // would let the user believe a colour was set.
        uint8_t ovrR = 0, ovrG = 0, ovrB = 0;
        bool haveColorOverride = false;
        if (colorArg.present) {
            if (!sweepArg.present && !singleArg.present) {
                LogDebug("[kbmode] --kbcolor only applies to --kbmode/--kbmode-sweep - nothing was written");
                return 2;
            }
            if (!colorArg.hasValue || !cli::ParseRgb(colorArg.value, ovrR, ovrG, ovrB)) {
                LogDebug("[kbmode] --kbcolor needs exactly six hex digits (RRGGBB) - nothing was written");
                return 2;
            }
            haveColorOverride = true;
        }

        // Which question --confirm asks. A malformed --ask is refused rather
        // than defaulted: the whole value of these dialogs is that the answer
        // belongs to the question that was on screen, and quietly substituting a
        // different question destroys exactly that (rule 1).
        cli::AskKind askKind = cli::ASK_MOTION;
        if (!cli::ResolveAsk(askArg, askKind)) {
            LogDebug("[kbmode] --ask needs motion|lit|perkey - nothing was written");
            return 2;
        }

        // The bytes the sweep walks. Default is the full 0x00..0x14 range; with
        // --kbmode-only it is exactly the listed values, in the given order.
        std::vector<uint8_t> sweepModes;
        if (onlyArg.present) {
            if (!onlyArg.hasValue || !cli::ParseByteList(onlyArg.value, sweepModes, 64)) {
                LogDebug("[kbmode] --kbmode-only needs a comma-separated byte list - nothing was written");
                return 2;
            }
        } else {
            for (int m = 0x00; m <= 0x14; m++) sweepModes.push_back((uint8_t)m);
        }

        if (sweepArg.present || singleArg.present) {
            // The sweep drives SetEVisionKeyboard, which is dry-run guarded -
            // but without this branch it would still walk 21 steps, sleep for
            // the full hold time each and fill the report with "READ FAILED"
            // rows. Nothing was attempted, so the report says exactly that.
            if (geraete.trockenlauf) {
                std::wstring dir = GetAppDataPath() + L"\\docs";
                SHCreateDirectoryExW(NULL, dir.c_str(), NULL);
                FILE* fp = _wfopen((dir + L"\\kbmode_probe.txt").c_str(), L"w");
                if (fp) {
                    fprintf(fp, "EVision GK650 keyboard mode probe\n"
                                "DRY RUN - no write was sent and no value was read.\n"
                                "Run without --dry-run to probe the hardware.\n");
                    fclose(fp);
                }
                LogDebug("[dry-run] --kbmode/--kbmode-sweep skipped - "
                         "would write mode bytes to keyboard flash");
                return 0;
            }

            if (!AcquireProbeLock())
                return ProbeLockBusy(GetAppDataPath() + L"\\docs\\kbmode_probe.txt", "kbmode");

            LadeEinstellungen();

            const uint8_t pr = haveColorOverride ? ovrR : stand.red;
            const uint8_t pg = haveColorOverride ? ovrG : stand.green;
            const uint8_t pb = haveColorOverride ? ovrB : stand.blue;
            // Full brightness so a working effect is unmistakable, and a non-zero
            // speed because an animation at speed 0 does not visibly move.
            const uint8_t pbright = 4;
            const uint8_t pspeed  = stand.speed ? stand.speed : (uint8_t)2;

            const int holdMs = cli::HoldSeconds(sweepArg, 5, 1, 60) * 1000;

            // Snapshot before the first write. Read-only, so it also answers
            // "does the device respond at all" before anything is sent - and it
            // is what the rollback at the end restores. Each probe step below
            // does its own hid_init/hid_exit, so the snapshot and the restore
            // bracket themselves the same way instead of nesting.
            uint8_t  kbBefore[18] = {0};
            uint8_t  snapProfile  = 0;
            uint16_t snapOffset   = 0;
            hid_init();
            const bool haveSnapshot = ReadEVisionKeyboardPayload(kbBefore, &snapProfile, &snapOffset);
            hid_exit();

            // Only the sweep rolls back. --kbmode=<n> means "put the keyboard on
            // this mode and leave it there", so the header must not promise a
            // restore that never happens - a report that claims an action it did
            // not take is the same defect as a status line claiming an unverified
            // write succeeded.
            const bool willRestore = sweepArg.present && haveSnapshot;

            std::wstring dir = GetAppDataPath() + L"\\docs";
            SHCreateDirectoryExW(NULL, dir.c_str(), NULL);
            FILE* fp = _wfopen((dir + L"\\kbmode_probe.txt").c_str(), L"w");

            if (fp) {
                fprintf(fp, "EVision GK650 keyboard mode probe\n");
                fprintf(fp, "colour=%02X%02X%02X%s brightness=%d speed=%d hold=%dms\n",
                        pr, pg, pb,
                        haveColorOverride ? " (--kbcolor, not the saved colour)" : "",
                        pbright, pspeed, holdMs);
                if (haveSnapshot) {
                    fprintf(fp, "active profile=%d  keyboard block=0x%02X\n",
                            (int)snapProfile, (unsigned)snapOffset);
                    fprintf(fp, "block before probe:");
                    for (int i = 0; i < 18; i++) fprintf(fp, " %02X", kbBefore[i]);
                    fprintf(fp, "%s\n", willRestore
                            ? "   (restored at the end)"
                            : "   (single mode - NOT restored, see below)");
                } else {
                    fprintf(fp, "WARNING: could not read the keyboard block before starting -\n"
                                "         no snapshot, so nothing will be restored afterwards.\n");
                }
                fprintf(fp, "'got' columns are read back from the device after the write.\n");
                if (sweepArg.present) {
                    fprintf(fp, "modes walked (%d):", (int)sweepModes.size());
                    for (size_t si = 0; si < sweepModes.size(); si++)
                        fprintf(fp, " 0x%02X", sweepModes[si]);
                    fprintf(fp, "%s\n", onlyArg.present ? "   (--kbmode-only)" : "   (default range)");
                }
                // Which question was asked belongs in the report, not just in
                // the command line: an answer only means something together
                // with the question it answered.
                fprintf(fp, "question asked per step: %s\n\n",
                        askKind == cli::ASK_PERKEY
                            ? "perkey - are DIFFERENT keys showing DIFFERENT colours?"
                        : askKind == cli::ASK_LIT
                            ? "lit - is the keyboard lit at all?"
                            : "motion - does anything move?");
                fprintf(fp, "%s\n",
                        confirmArg.present
                            ? "The animated? column is answered per step in a dialog, while the\n"
                              "mode is still on the keyboard."
                            : "The animated? column has to be filled in by hand afterwards -\n"
                              "use --confirm to be asked per step instead.");
                fprintf(fp, "  t[s]  mode  writeRes readRes  got:mode br sp  rgb       "
                            "verdict      animated?\n");
                fprintf(fp, "  ----  ----  -------- -------  -------- --  --  --------  "
                            "-----------  -------------\n");
                fflush(fp);
            }

            // Full read-back of the 18-byte block so the bytes the write path
            // does NOT set stay visible - notably +0x0A, which is where the edge
            // payload keeps its commit/save flag.
            auto dumpBlock = [&](const KbVerifyResult& v) {
                if (!fp || !v.valid) return;
                fprintf(fp, "        block +0x01..+0x12:");
                for (int i = 0; i < 18; i++) fprintf(fp, " %02X", v.got[i]);
                fprintf(fp, "\n        (+0x0A = %02X)\n", v.got[9]);
                fflush(fp);
            };

            int rc = 0;

            // --confirm turns the hold time into a question, exactly as in the
            // edge probe: the state stays on the keyboard while the dialog asks
            // about it, so nothing has to be reconstructed from a t[s] column
            // afterwards. Without it the run behaves as before.
            const bool confirm = confirmArg.present;
            bool sweepAborted  = false;

            // A REJECTED row is a *result*, not an error - which mode bytes the
            // firmware refuses is exactly what this probe is for. A failed
            // read-back is an error: then the step measured nothing, and the exit
            // code has to say so instead of letting a gap-filled report look
            // finished. Same split as the edge probe below.
            auto probeOne = [&](uint8_t mode, int tSec) {
                hid_init();
                geraete.SetEVisionKeyboard(pr, pg, pb, mode, pbright, pspeed);
                hid_exit();

                const KbVerifyResult& v = geraete.tastaturBefund;
                const char* verdict = !v.valid          ? "READ FAILED"
                                    : v.got[0] != mode  ? "REJECTED"
                                    : "accepted";
                if (!v.valid) rc = 1;

                // Asked while this mode is still on the keyboard. A dismissed
                // dialog is "abgebrochen", never "nein" (rule 1).
                const char* answer = "______";
                if (confirm) {
                    // --ask picks the question. "Does anything move?" is the
                    // right question for an animation sweep and the wrong one
                    // for the per-key hunt, where the modes under test are
                    // precisely the ones that do NOT animate - answering "nein"
                    // to motion there says nothing about whether the colour
                    // table renders.
                    const wchar_t* question =
                        askKind == cli::ASK_PERKEY
                            ? L"Zeigen jetzt VERSCHIEDENE Tasten VERSCHIEDENE Farben?"
                        : askKind == cli::ASK_LIT
                            ? L"Leuchtet die Tastatur jetzt ueberhaupt?"
                            : L"Bewegt sich an der Tastaturbeleuchtung etwas?";
                    wchar_t msg[640];
                    swprintf(msg, 640,
                             L"Modus 0x%02X ist jetzt gesetzt.\n\n"
                             L"%s\n\n"
                             L"Abbrechen beendet den Sweep und stellt den vorherigen\n"
                             L"Zustand wieder her.",
                             (unsigned)mode, question);
                    const int res = MessageBoxW(NULL, msg, L"OneClickRGB Tastatur-Sweep",
                                                MB_YESNOCANCEL | MB_ICONQUESTION |
                                                MB_SETFOREGROUND | MB_TOPMOST);
                    if      (res == IDYES) answer = "ja";
                    else if (res == IDNO)  answer = "nein";
                    else { answer = "abgebrochen"; sweepAborted = true; }
                }

                if (fp) {
                    fprintf(fp, "  %4d  0x%02X  %8d %7d      0x%02X %2d  %2d  %02X%02X%02X    "
                                "%-11s  %s\n",
                            tSec, mode, v.writeRes, v.readRes,
                            v.got[0], v.got[1], v.got[2],
                            v.got[5], v.got[6], v.got[7], verdict, answer);
                    fflush(fp);
                }
                dumpBlock(v);
            };

            if (sweepArg.present) {
                // Default 0x00..0x14 rather than just the 11 table entries: if
                // Breathing is not 0x05, the real value is most likely a
                // neighbour that the table never lists. --kbmode-only narrows
                // that to a named set - five candidates instead of twenty-one is
                // the difference between a question someone answers and a
                // question someone abandons halfway.
                int tSec = 0;
                for (size_t si = 0; si < sweepModes.size(); si++) {
                    probeOne(sweepModes[si], tSec);
                    if (sweepAborted) break;
                    if (!confirm) Sleep(holdMs);   // --confirm waits on the dialog
                    tSec += holdMs / 1000;
                }
                if (fp && !confirm) {
                    fprintf(fp, "\nWatch the keyboard while this runs and note the wall-clock\n"
                                "second at which it animates; the t[s] column maps that back to\n"
                                "the mode byte. 'accepted' only means the byte was stored - it\n"
                                "does not prove the effect renders.\n");
                }
            } else {
                // Strict parse: strtol() used to turn "--kbmode=banana" into 0
                // and then probe mode 0x00 while the report claimed the user's
                // request. A bad argument now says so and writes nothing.
                uint8_t m = 0;
                if (!singleArg.hasValue || !cli::ParseByte(singleArg.value, m)) {
                    if (fp) {
                        fprintf(fp, "  ERROR: --kbmode needs a value 0..255 "
                                    "(decimal or 0x-hex). Nothing was written.\n");
                        fclose(fp);
                    }
                    LogDebug("[kbmode] --kbmode: invalid or missing value - nothing was written");
                    return 2;
                }
                probeOne(m, 0);
            }

            if (sweepAborted) {
                rc = 2;
                if (fp) fprintf(fp, "\nABGEBROCHEN - die restlichen Modi wurden nicht gestellt.\n"
                                    "Der Report ist unvollstaendig und belegt nichts ueber sie.\n");
            }

            // Put the keyboard back the way it was found. Same 18 bytes, same
            // offset, verified by read-back - a diagnostic that changes state it
            // was only supposed to measure is how the edge strip ended up parked
            // on an undocumented mode after the earlier edge-diagnose run.
            if (willRestore) {
                hid_init();
                const bool restored = geraete.RestoreEVisionKeyboardPayload(kbBefore);
                hid_exit();
                if (fp) {
                    fprintf(fp, "\nrestore of the pre-probe block:");
                    for (int i = 0; i < 18; i++) fprintf(fp, " %02X", kbBefore[i]);
                    fprintf(fp, "  -> %s\n", restored ? "verified" : "FAILED (read-back differs)");
                }
                if (!restored) rc = 1;
            } else if (singleArg.present && fp) {
                fprintf(fp, "\nSingle mode set - not restored (that is the point of\n"
                            "--kbmode=<n>). Run an apply to return to the UI state.\n");
            }

            if (fp) fclose(fp);
            ReleaseProbeLock();
            {
                char done[256];
                snprintf(done, sizeof(done),
                         "[kbmode] rc=%d - report: %%APPDATA%%\\OneClickRGB\\docs\\kbmode_probe.txt",
                         rc);
                LogDebug(done);
            }
            return rc;
        }
    }

    // Live EDGE probe - the mirror image of the --kbmode block above, for the
    // edge payload at profile_base+0x1E instead of the keyboard block at +0x01.
    //
    // Why it has to exist: the edge strip takes colour and static/off, but no
    // effect moves - and the mode byte writes, reads back and matches. Under
    // CLAUDE.md rule 1 a matching read-back proves only that the firmware
    // *stored* the byte, never that it *renders* it. Distinguishing the two
    // needs a human watching a light while something walks the byte values, and
    // --kbmode/--kbmode-sweep cannot do it: they address +0x01.
    //
    //   --edgemode=<n>            write one mode (decimal or 0x-hex), verify, exit
    //   --edgemode-sweep[=sec]    walk 0x00..0x0A, hold each <sec> (default 5)
    //   --edgespeed-sweep[=sec]   hold one animated mode, walk speed 0..5
    //   --edgespeed-mode=<n>      which mode --edgespeed-sweep holds (default 0x03)
    //
    // Report: %APPDATA%\OneClickRGB\docs\edgemode_probe.txt
    //
    // Rule 2 stays intact: the only bytes written are the ten documented ones at
    // profile_base+0x1E, through SetEVisionEdge - the production path. Only the
    // *values* vary, never the offsets. The payload found before the first step
    // is restored afterwards, so a probe run does not leave the strip parked on
    // whatever byte happened to come last (which is how the strip ended up on
    // the undocumented mode 0x04 after the earlier edge-diagnose run).
    {
        const cli::Flag oneArg    = cli::Find(lpCmdLine, "--edgemode");
        const cli::Flag modeSweep = cli::Find(lpCmdLine, "--edgemode-sweep");
        const cli::Flag spdSweep  = cli::Find(lpCmdLine, "--edgespeed-sweep");
        const cli::Flag spdMode   = cli::Find(lpCmdLine, "--edgespeed-mode");
        const cli::Flag confirmArg = cli::Find(lpCmdLine, "--confirm");
        const cli::Flag askArg     = cli::Find(lpCmdLine, "--ask");
        const int actions = cli::CountPresent({&oneArg, &modeSweep, &spdSweep});

        if (actions > 0) {
            // Same modifier as on the keyboard path, and refused the same way
            // when it is malformed: a dialog that asks a different question than
            // the one the user selected collects an answer to nothing.
            cli::AskKind askKind = cli::ASK_MOTION;
            if (!cli::ResolveAsk(askArg, askKind)) {
                LogDebug("[edgeprobe] --ask needs motion|lit|perkey - nothing was written");
                return 2;
            }
            std::wstring dir = GetAppDataPath() + L"\\docs";
            SHCreateDirectoryExW(NULL, dir.c_str(), NULL);
            const std::wstring reportPath = dir + L"\\edgemode_probe.txt";

            // Mutually exclusive actions are refused, not ranked. cli::Find
            // matches whole tokens, so --edgemode= and --edgemode-sweep cannot
            // catch each other the way substring matching would; if both are
            // given anyway, that is a mistake worth naming rather than resolving
            // by precedence behind the user's back.
            if (actions > 1) {
                FILE* fe = _wfopen(reportPath.c_str(), L"w");
                if (fe) {
                    fprintf(fe, "EVision GK650 edge probe\n"
                                "ERROR: --edgemode / --edgemode-sweep / --edgespeed-sweep are\n"
                                "mutually exclusive. Nothing was written.\n");
                    fclose(fe);
                }
                LogDebug("[edgeprobe] more than one action flag given - nothing was written");
                return 2;
            }

            // Dry run bails out here, before the first sleep. The old kbmode
            // probe walked all its steps under --dry-run, slept the full hold
            // time each and filled the report with READ FAILED rows for writes
            // it had never attempted. Nothing was tried, so the report says
            // exactly that and the process exits at once.
            if (geraete.trockenlauf) {
                FILE* fe = _wfopen(reportPath.c_str(), L"w");
                if (fe) {
                    fprintf(fe, "EVision GK650 edge probe\n"
                                "DRY RUN - no write was sent and no value was read.\n"
                                "Run without --dry-run to probe the hardware.\n");
                    fclose(fe);
                }
                LogDebug("[dry-run] --edgemode/--edgemode-sweep/--edgespeed-sweep skipped - "
                         "would write the edge payload to keyboard flash");
                return 0;
            }

            if (!AcquireProbeLock()) return ProbeLockBusy(reportPath, "edgeprobe");

            LadeEinstellungen();

            const uint8_t pr = stand.red, pg = stand.green, pb = stand.blue;

            // Fixed, not taken from the saved settings: a probe whose parameters
            // depend on whatever the user last had in the UI is not reproducible.
            // Brightness 4 so a running effect is unmistakable, speed 2 as a
            // mid-range value that means "moving" whichever way the polarity of
            // +0x20 turns out to run - that polarity is what --edgespeed-sweep
            // is here to settle.
            const uint8_t pbright = EFFECT_BRIGHTNESS_MAX;
            const uint8_t pspeed  = 2;

            int holdMs = 5000;
            if (modeSweep.present) holdMs = cli::HoldSeconds(modeSweep, 5, 1, 60) * 1000;
            if (spdSweep.present)  holdMs = cli::HoldSeconds(spdSweep,  5, 1, 60) * 1000;

            hid_init();

            // Snapshot first - read-only, so it also tells us whether the device
            // answers at all before any write is attempted.
            uint8_t before[10] = {0};
            uint8_t snapProfile = 0;
            uint16_t snapOffset = 0;
            const bool haveSnapshot = ReadEVisionEdgePayload(before, &snapProfile, &snapOffset);

            // Only the sweeps roll back; --edgemode=<n> is meant to leave the
            // strip where it put it. The header must not promise otherwise -
            // a report that claims a restore that never happens is the same
            // defect as a status line claiming an unverified write succeeded.
            const bool willRestore = (modeSweep.present || spdSweep.present) && haveSnapshot;

            FILE* fp = _wfopen(reportPath.c_str(), L"w");
            if (fp) {
                fprintf(fp, "EVision GK650 edge mode probe (payload at profile_base+0x1E)\n");
                // During a speed sweep the speed is the variable, so naming one
                // fixed value here would describe a run that did not happen. The
                // per-step spd column is the truth either way.
                if (spdSweep.present) {
                    fprintf(fp, "colour=%02X%02X%02X brightness=%d speed=sweep 0..%d hold=%dms\n",
                            pr, pg, pb, pbright, (int)EFFECT_SPEED_MAX, holdMs);
                } else {
                    fprintf(fp, "colour=%02X%02X%02X brightness=%d speed=%d hold=%dms\n",
                            pr, pg, pb, pbright, pspeed, holdMs);
                }
                if (haveSnapshot) {
                    fprintf(fp, "active profile=%d  edge slot=0x%02X\n",
                            (int)snapProfile, (unsigned)snapOffset);
                    fprintf(fp, "payload before probe:");
                    for (int i = 0; i < 10; i++) fprintf(fp, " %02X", before[i]);
                    fprintf(fp, "%s\n", willRestore
                            ? "   (restored at the end)"
                            : "   (single mode - NOT restored, see below)");
                } else {
                    fprintf(fp, "WARNING: could not read the edge slot before starting -\n"
                                "         no snapshot, so nothing will be restored afterwards.\n");
                }
                fprintf(fp, "\nAll 'got' bytes are read back from the device after the write.\n"
                            "Layout: [mode bright speed dir rand R G B coloff save]\n"
                            "The verdict only says whether the firmware STORED the payload.\n"
                            "%s\n\n",
                        confirmArg.present
                            ? "The animated? column is answered per step in a dialog, while the\n"
                              "state is still on the strip."
                            : "Whether the strip animates is the column you fill in yourself.");
                fprintf(fp, "  t[s]  mode  spd  wRes rRes  got[0..9]                        "
                            "verdict      confidence   animated?\n");
                fprintf(fp, "  ----  ----  ---  ---- ----  -------------------------------  "
                            "-----------  -----------  -------------\n");
                fflush(fp);
            }

            int rc = 0;

            // --confirm turns the hold time into a question. Why it exists: an
            // animated? column that a human is meant to fill in afterwards stays
            // empty - the run on 2026-08-17 wrote all eleven modes flawlessly and
            // measured nothing, because the protocol asked for 55 seconds of
            // uninterrupted watching plus a seconds-to-byte reconstruction. The
            // dialog holds the state while the question is on screen, so there is
            // nothing to reconstruct and nothing to remember.
            const bool confirm = confirmArg.present;
            bool sweepAborted  = false;

            // One step: drive the production path, then report what came back.
            // A REJECTED row is a *result*, not an error - finding out which mode
            // bytes the firmware refuses is the point. A failed read-back is an
            // error though: then the probe measured nothing, and the exit code
            // has to say so instead of letting an incomplete report look finished.
            auto probeStep = [&](uint8_t mode, uint8_t spd, int tSec) {
                geraete.SetEVisionEdge(pr, pg, pb, mode, pbright, spd);

                const EdgeVerifyResult& v = geraete.kantenBefund;
                // Brightness is forced to 0 for OFF by the production path, so
                // compare against what it actually intended to write, not against
                // the probe's own parameters.
                bool stored = v.valid &&
                              v.got[0] == v.want[0] && v.got[1] == v.want[1] &&
                              v.got[2] == v.want[2] && v.got[5] == v.want[5] &&
                              v.got[6] == v.want[6] && v.got[7] == v.want[7];
                const char* verdict = !v.valid ? "READ FAILED" : (stored ? "accepted" : "REJECTED");
                if (!v.valid) rc = 1;
                const char* conf = (EdgeModeConfidenceOf(mode) == EDGE_CONF_RENDER_SEEN)
                                 ? "seen"      // already observed rendering
                                 : "stored?";  // never observed rendering

                // Asked while this state is still showing, never afterwards. A
                // dismissed dialog is "abgebrochen", not "nein" - an answer
                // nobody gave must not become a measurement (rule 1).
                const char* answer = "______";
                if (confirm) {
                    const wchar_t* question =
                        askKind == cli::ASK_PERKEY
                            ? L"Zeigen jetzt VERSCHIEDENE Stellen VERSCHIEDENE Farben?"
                        : askKind == cli::ASK_LIT
                            ? L"Leuchtet die Randbeleuchtung jetzt ueberhaupt?"
                            : L"Bewegt sich an der Randbeleuchtung etwas?";
                    wchar_t msg[640];
                    swprintf(msg, 640,
                             L"Modus 0x%02X, Tempo %d ist jetzt gesetzt.\n\n"
                             L"%s\n\n"
                             L"Abbrechen beendet den Sweep und stellt den vorherigen\n"
                             L"Zustand wieder her.",
                             (unsigned)mode, (int)spd, question);
                    const int res = MessageBoxW(NULL, msg, L"OneClickRGB Edge-Sweep",
                                                MB_YESNOCANCEL | MB_ICONQUESTION |
                                                MB_SETFOREGROUND | MB_TOPMOST);
                    if      (res == IDYES) answer = "ja";
                    else if (res == IDNO)  answer = "nein";
                    else { answer = "abgebrochen"; sweepAborted = true; }
                }

                if (fp) {
                    fprintf(fp, "  %4d  0x%02X  %3d  %4d %4d ", tSec, mode, spd,
                            v.writeRes, v.readRes);
                    for (int i = 0; i < 10; i++) fprintf(fp, " %02X", v.got[i]);
                    fprintf(fp, "  %-11s  %-11s  %-13s  (%s)\n",
                            verdict, conf, answer, EdgeModeName(mode));
                    if (v.valid && !stored) {
                        for (int i = 0; i < 10; i++)
                            if (v.got[i] != v.want[i])
                                fprintf(fp, "        byte[%d]: want %02X, got %02X\n",
                                        i, v.want[i], v.got[i]);
                    }
                    fflush(fp);
                }
            };

            if (modeSweep.present) {
                // 0x00..0x0A: the four documented values plus their neighbours.
                // Only 0x00 and 0x05 have ever been seen on the strip; if
                // Breathing is not 0x03, the real byte is most likely nearby.
                int tSec = 0;
                for (uint8_t m = 0x00; m <= 0x0A; m++) {
                    probeStep(m, pspeed, tSec);
                    if (sweepAborted) break;
                    if (!confirm) Sleep(holdMs);   // --confirm waits on the dialog
                    tSec += holdMs / 1000;
                }
                if (fp && !confirm) {
                    fprintf(fp, "\nWatch the strip while this runs and note the wall-clock second\n"
                                "at which it starts moving; the t[s] column maps that back to the\n"
                                "mode byte. 'accepted' means stored, nothing more.\n");
                }
            } else if (spdSweep.present) {
                // Which mode to hold while the speed byte walks. Default 0x03
                // (Breathing) because it is the one the user reported as frozen.
                uint8_t holdMode = EDGE_MODE_BREATHING;
                if (spdMode.present) {
                    if (!spdMode.hasValue || !cli::ParseByte(spdMode.value, holdMode)) {
                        if (fp) {
                            fprintf(fp, "  ERROR: --edgespeed-mode needs a value 0..255 "
                                        "(decimal or 0x-hex). Nothing was written.\n");
                            fclose(fp);
                        }
                        LogDebug("[edgeprobe] --edgespeed-mode: invalid value - nothing was written");
                        hid_exit();
                        return 2;
                    }
                }
                if (fp) fprintf(fp, "  (holding mode 0x%02X while speed walks 0..%d)\n",
                                holdMode, (int)EFFECT_SPEED_MAX);
                int tSec = 0;
                for (uint8_t s = 0; s <= EFFECT_SPEED_MAX; s++) {
                    probeStep(holdMode, s, tSec);
                    if (sweepAborted) break;
                    if (!confirm) Sleep(holdMs);   // --confirm waits on the dialog
                    tSec += holdMs / 1000;
                }
                if (fp) {
                    fprintf(fp, "\nThis settles the open question about +0x20: the comment in\n"
                                "SetEVisionKeyboard claimed speed was inverted while the kbmode\n"
                                "probe next to it assumed the opposite, and neither had been\n"
                                "checked against a moving light. Note for each row whether the\n"
                                "strip moves and how fast - if 0 is the fast end, the slider is\n"
                                "inverted and Beast.rgb's speed=0 was never 'stopped' at all.\n");
                }
            } else {
                uint8_t m = 0;
                if (!oneArg.hasValue || !cli::ParseByte(oneArg.value, m)) {
                    if (fp) {
                        fprintf(fp, "  ERROR: --edgemode needs a value 0..255 "
                                    "(decimal or 0x-hex). Nothing was written.\n");
                        fclose(fp);
                    }
                    LogDebug("[edgeprobe] --edgemode: invalid or missing value - nothing was written");
                    hid_exit();
                    return 2;
                }
                probeStep(m, pspeed, 0);
                // A single --edgemode is an explicit "put the strip on this mode
                // and leave it there", so it keeps what it set instead of being
                // rolled back. Only the sweeps restore.
                if (fp) fprintf(fp, "\nSingle mode set - not restored (that is the point of\n"
                                    "--edgemode=<n>). Run an apply to return to the UI state.\n");
                if (!geraete.kantenBefund.valid || geraete.kantenBefund.got[0] != m) rc = 1;
            }

            if (sweepAborted) {
                rc = 2;
                if (fp) fprintf(fp, "\nABGEBROCHEN - die restlichen Modi wurden nicht gestellt.\n"
                                    "Der Report ist unvollstaendig und belegt nichts ueber sie.\n");
            }

            // Put the strip back the way it was found. Same offset, same ten
            // bytes, verified by read-back - a diagnostic that changes state it
            // was only supposed to measure is how the previous run left the strip
            // on an undocumented mode. An aborted run needs this most of all.
            if (willRestore) {
                const bool restored = geraete.RestoreEVisionEdgePayload(before);
                if (fp) {
                    fprintf(fp, "\nrestore of the pre-probe payload:");
                    for (int i = 0; i < 10; i++) fprintf(fp, " %02X", before[i]);
                    fprintf(fp, "  -> %s\n", restored ? "verified" : "FAILED (read-back differs)");
                }
                if (!restored) rc = 1;
            }

            if (fp) fclose(fp);
            hid_exit();
            ReleaseProbeLock();
            {
                char done[256];
                snprintf(done, sizeof(done),
                         "[edgeprobe] rc=%d - report: %%APPDATA%%\\OneClickRGB\\docs\\edgemode_probe.txt",
                         rc);
                LogDebug(done);
            }
            return rc;
        }
    }

    // Anchor probe: does the firmware render this block AT ALL?
    //
    //   --rendercheck=edge    four held states on the edge payload (+0x1E)
    //   --rendercheck=kb      the same on the keyboard block (+0x01)
    //
    // Why this exists. Every measurement so far produced a technically flawless
    // report - written, read back byte-identical, restored, exit 0 - and settled
    // nothing, because the only column that carries the answer ("did the light
    // change?") is the one no program can fill. The protocol asked a human to
    // watch a strip for 55 seconds straight and afterwards map wall-clock
    // seconds back to byte values through a t[s] column. Nobody measures
    // reliably that way, and an empty animated? column is what it produced.
    //
    // So this probe inverts the arrangement: it holds ONE state, asks ONE
    // yes/no question about exactly that state while it is still showing, and
    // writes the answer into the report itself. Four steps are enough to decide
    // whether this memory drives the lighting at all:
    //
    //   white -> "is it white?"    off   -> "is it dark?"
    //   red   -> "is it red?"      green -> "is it green?"
    //
    // If off does not darken and no colour arrives, the block is storage rather
    // than state, and every further mode sweep is wasted - that is the branch
    // this probe exists to decide, and it prints the verdict itself.
    //
    // A dismissed dialog is recorded as "unanswered", never as "no": an answer
    // nobody gave must not turn into a measurement (CLAUDE.md rule 1).
    //
    // Rule 2 is untouched - the states go out through SetEVisionEdge /
    // SetEVisionKeyboard, so only documented payload bytes move, and the
    // pre-probe payload is snapshotted and restored exactly like the sweeps do.
    //
    // Dialog strings are deliberately ASCII-only: this file has no BOM and the
    // build passes no /utf-8, so raw UTF-8 bytes inside L"..." would be decoded
    // as CP1252 and reach the user as mojibake.
    {
        const cli::Flag rcFlag = cli::Find(lpCmdLine, "--rendercheck");
        if (rcFlag.present) {
            std::wstring dir = GetAppDataPath() + L"\\docs";
            SHCreateDirectoryExW(NULL, dir.c_str(), NULL);

            const bool wantEdge = rcFlag.hasValue && rcFlag.value == "edge";
            const bool wantKb   = rcFlag.hasValue && rcFlag.value == "kb";

            // One report per target, not one shared file. Two runs writing the
            // same path interleaved their output into a single unreadable
            // report on 2026-08-17 - a header from one run above rows and a
            // restore line from the other. Separate names also mean the edge
            // result survives when the keyboard run follows it.
            const std::wstring reportPath =
                dir + (wantEdge ? L"\\rendercheck_edge.txt"
                     : wantKb   ? L"\\rendercheck_kb.txt"
                                : L"\\rendercheck.txt");

            if (!wantEdge && !wantKb) {
                FILE* fe = _wfopen(reportPath.c_str(), L"w");
                if (fe) {
                    fprintf(fe, "EVision GK650 render check\n"
                                "ERROR: --rendercheck needs a target - use --rendercheck=edge\n"
                                "or --rendercheck=kb. Nothing was written.\n");
                    fclose(fe);
                }
                LogDebug("[rendercheck] missing or unknown target - nothing was written");
                return 2;
            }

            // Must bail out BEFORE the first dialog: check_dryrun_flags.ps1 runs
            // unattended, and a MessageBox waiting for a click would hang it
            // until the test's timeout instead of failing honestly.
            if (geraete.trockenlauf) {
                FILE* fe = _wfopen(reportPath.c_str(), L"w");
                if (fe) {
                    fprintf(fe, "EVision GK650 render check\n"
                                "DRY RUN - nothing was written and no question was asked.\n"
                                "Run without --dry-run to probe the hardware.\n");
                    fclose(fe);
                }
                LogDebug("[dry-run] --rendercheck skipped - would write the payload and open dialogs");
                return 0;
            }

            // Exclusivity before the first HID access - without it the
            // read-backs below are not evidence about our own writes.
            if (!AcquireProbeLock()) return ProbeLockBusy(reportPath, "rendercheck");

            LadeEinstellungen();
            hid_init();

            uint8_t  edgeBefore[10] = {0};
            uint8_t  kbBefore[18]   = {0};
            uint8_t  snapProfile    = 0;
            uint16_t snapOffset     = 0;
            const bool haveSnapshot = wantEdge
                ? ReadEVisionEdgePayload(edgeBefore, &snapProfile, &snapOffset)
                : ReadEVisionKeyboardPayload(kbBefore, &snapProfile, &snapOffset);

            const char* targetName = wantEdge ? "edge" : "keyboard";
            const wchar_t* targetW = wantEdge ? L"Randbeleuchtung (Edge)" : L"Tastaturbeleuchtung";

            FILE* fp = _wfopen(reportPath.c_str(), L"w");
            if (fp) {
                fprintf(fp, "EVision GK650 render check - target: %s\n", targetName);
                if (haveSnapshot) {
                    fprintf(fp, "active profile=%d  slot=0x%02X\n",
                            (int)snapProfile, (unsigned)snapOffset);
                    fprintf(fp, "payload before probe:");
                    const int n = wantEdge ? 10 : 18;
                    const uint8_t* src = wantEdge ? edgeBefore : kbBefore;
                    for (int i = 0; i < n; i++) fprintf(fp, " %02X", src[i]);
                    fprintf(fp, "   (restored at the end)\n");
                } else {
                    fprintf(fp, "WARNING: could not read the slot before starting - no\n"
                                "         snapshot, so nothing will be restored afterwards.\n");
                }
                fprintf(fp, "\nEach step holds ONE state and asks ONE question about it while\n"
                            "that state is still showing. 'verified' is the read-back from the\n"
                            "device; 'answer' is what a human saw. A dismissed dialog is\n"
                            "recorded as unanswered - never as no.\n\n");
                fprintf(fp, "  step  state  verified  answer\n");
                fprintf(fp, "  ----  -----  --------  ------------\n");
                fflush(fp);
            }

            struct RcStep {
                const wchar_t* question;
                const char*    label;
                uint8_t r, g, b;
                uint8_t bright;
                bool    dark;     // edge: EDGE_MODE_OFF, keyboard: brightness 0
            };
            const RcStep steps[4] = {
                { L"Leuchtet es jetzt WEISS (hell)?", "white", 255, 255, 255, 4, false },
                { L"Ist es jetzt AUS (dunkel)?",      "off",     0,   0,   0, 0, true  },
                { L"Leuchtet es jetzt ROT?",          "red",   255,   0,   0, 4, false },
                { L"Leuchtet es jetzt GRUEN?",        "green",   0, 255,   0, 4, false },
            };

            int  rc        = 0;
            bool aborted   = false;
            // 0 = unanswered, 1 = yes, 2 = no. Index matches steps[].
            int  answers[4] = {0, 0, 0, 0};

            for (int i = 0; i < 4 && !aborted; i++) {
                const RcStep& s = steps[i];

                bool verified;
                if (wantEdge) {
                    const uint8_t mode = s.dark ? (uint8_t)EDGE_MODE_OFF
                                                : (uint8_t)EDGE_MODE_STATIC;
                    geraete.SetEVisionEdge(s.r, s.g, s.b, mode, s.bright, 2);
                    verified = geraete.kantenBefund.valid && geraete.kantenBefund.writeRes >= 0 &&
                               geraete.kantenBefund.got[0] == geraete.kantenBefund.want[0];
                } else {
                    geraete.SetEVisionKeyboard(s.r, s.g, s.b, (uint8_t)KB_MODE_STATIC, s.bright, 2);
                    verified = geraete.tastaturBefund.valid &&
                               geraete.tastaturBefund.got[0] == (uint8_t)KB_MODE_STATIC &&
                               geraete.tastaturBefund.got[1] == s.bright;
                }
                if (!verified) rc = 1;

                wchar_t msg[512];
                swprintf(msg, 512,
                         L"Schritt %d von 4 - %s\n\n"
                         L"%s\n\n"
                         L"Ja / Nein beantworten. Abbrechen beendet den Test und stellt\n"
                         L"den vorherigen Zustand wieder her.",
                         i + 1, targetW, s.question);

                const int res = MessageBoxW(NULL, msg, L"OneClickRGB Render-Check",
                                            MB_YESNOCANCEL | MB_ICONQUESTION |
                                            MB_SETFOREGROUND | MB_TOPMOST);
                if      (res == IDYES) answers[i] = 1;
                else if (res == IDNO)  answers[i] = 2;
                else { aborted = true; answers[i] = 0; }

                if (fp) {
                    const char* ans = answers[i] == 1 ? "ja"
                                    : answers[i] == 2 ? "nein"
                                    : "unbeantwortet";
                    fprintf(fp, "  %4d  %-5s  %-8s  %s\n",
                            i + 1, s.label, verified ? "yes" : "NO", ans);
                    fflush(fp);
                }
            }

            if (aborted) {
                rc = 2;
                if (fp) fprintf(fp, "\nABGEBROCHEN - die restlichen Schritte wurden nicht gestellt.\n"
                                    "Der Report ist unvollstaendig und belegt nichts ueber sie.\n");
            }

            // The verdict this probe exists for. Only stated when every step was
            // actually answered - a partial run must not produce a conclusion.
            if (fp && !aborted) {
                const bool anyYes = answers[0] == 1 || answers[1] == 1 ||
                                    answers[2] == 1 || answers[3] == 1;
                const bool allYes = answers[0] == 1 && answers[1] == 1 &&
                                    answers[2] == 1 && answers[3] == 1;
                fprintf(fp, "\nVERDICT: ");
                if (allYes) {
                    fprintf(fp, "the firmware renders this block live - colour and off both\n"
                                "arrive. What is left is which MODE bytes it implements; that is\n"
                                "what --%smode-sweep --confirm measures next.\n",
                            wantEdge ? "edge" : "kb");
                } else if (!anyYes) {
                    fprintf(fp, "nothing visible reacted to any of the four states, although the\n"
                                "device stored and returned every payload. For this target the\n"
                                "config memory is storage, not live state - further mode sweeps\n"
                                "cannot answer anything. Next lever is --kbwatch (read-only):\n"
                                "let the keyboard change its own lighting and watch which bytes\n"
                                "move.\n");
                } else {
                    fprintf(fp, "partial - some states arrived, others did not. Note exactly which\n"
                                "in docs/Keyboard_Protocol.md before drawing any conclusion; a\n"
                                "half-reacting block is a finding, not a measurement error.\n");
                }
            }

            // Put it back the way it was found, verified by read-back.
            if (haveSnapshot) {
                const bool restored = wantEdge
                    ? geraete.RestoreEVisionEdgePayload(edgeBefore)
                    : geraete.RestoreEVisionKeyboardPayload(kbBefore);
                if (fp) {
                    fprintf(fp, "\nrestore of the pre-probe payload:");
                    const int n = wantEdge ? 10 : 18;
                    const uint8_t* src = wantEdge ? edgeBefore : kbBefore;
                    for (int i = 0; i < n; i++) fprintf(fp, " %02X", src[i]);
                    fprintf(fp, "  -> %s\n", restored ? "verified" : "FAILED (read-back differs)");
                }
                if (!restored && rc == 0) rc = 1;
            }

            if (fp) fclose(fp);
            hid_exit();
            ReleaseProbeLock();
            {
                char done[256];
                snprintf(done, sizeof(done),
                         "[rendercheck] target=%s rc=%d - report: "
                         "%%APPDATA%%\\OneClickRGB\\docs\\rendercheck_%s.txt",
                         targetName, rc, wantEdge ? "edge" : "kb");
                LogDebug(done);
            }
            return rc;
        }
    }

    // Explicit, one-shot Win-key unlock: --unlock-winkey
    //
    // This is the write that used to run unconditionally and unverified inside
    // SetEVisionKeyboard, on every single apply. It is kept as an opt-in action
    // for one reason only: it is the write whose removal the user might notice,
    // so it stays reachable and testable rather than vanishing silently. What it
    // does is clear the two bytes at profile_base+0x14 in the ACTIVE profile.
    //
    // Read the report before believing it did anything. Section 4.1 of
    // docs/Keyboard_Protocol.md is evidence *against* this write mattering: with
    // the Win key locked, the key-remap table is intact and clearing the
    // per-profile flag at +0x2E left the key locked. The region +0x14..0x1D is
    // marked [?] - undecoded - and the current suspicion is that it holds the
    // edge zone's brightness and speed, in which case zeroing it is what froze
    // the edge animation in the first place.
    {
        const cli::Flag unlockArg = cli::Find(lpCmdLine, "--unlock-winkey");
        if (unlockArg.present) {
            std::wstring dir = GetAppDataPath() + L"\\docs";
            SHCreateDirectoryExW(NULL, dir.c_str(), NULL);
            const std::wstring reportPath = dir + L"\\unlock_winkey.txt";

            if (geraete.trockenlauf) {
                FILE* fe = _wfopen(reportPath.c_str(), L"w");
                if (fe) {
                    fprintf(fe, "Win-key unlock (profile_base+0x14)\n"
                                "DRY RUN - no write was sent and no value was read.\n");
                    fclose(fe);
                }
                LogDebug("[dry-run] --unlock-winkey skipped - would write 00 00 to profile+0x14");
                return 0;
            }

            if (!AcquireProbeLock()) return ProbeLockBusy(reportPath, "unlock-winkey");

            hid_init();
            hid_device* dev = nullptr;
            struct hid_device_info* devs = hid_enumerate(Devices::EVISION_VID, Devices::EVISION_PID);
            for (auto* c = devs; c; c = c->next)
                if (c->usage_page == Devices::EVISION_USAGE_PAGE) { dev = hid_open_path(c->path); break; }
            hid_free_enumeration(devs);

            int rc = 2;
            FILE* fp = _wfopen(reportPath.c_str(), L"w");
            if (!dev) {
                if (fp) fprintf(fp, "ERROR: EVision RGB interface not found - nothing written.\n");
                LogDebug("[unlock-winkey] device not found");
            } else {
                EVisionQuery(dev, 0x01, 0, nullptr, 0, nullptr);
                Sleep(20);
                uint8_t profile = 0;
                EVisionQuery(dev, 0x05, 0x00, nullptr, 1, &profile);
                if (profile > 2) profile = 0;
                const uint16_t off = (uint16_t)(profile * 0x40 + 0x14);

                // Read-modify-write scope: the full ten bytes of the undecoded
                // region are recorded so the previous contents stay recoverable,
                // but only the two bytes the old code touched are written. No
                // widening of the write range (CLAUDE.md rule 2).
                uint8_t region[10] = {0};
                const int beforeRes = EVisionQuery(dev, 0x05, off, nullptr, 10, region);
                const uint8_t zero[2] = {0x00, 0x00};
                const int wr = EVisionQuery(dev, 0x06, off, zero, 2, nullptr);
                Sleep(10);
                uint8_t after[10] = {0};
                const int afterRes = EVisionQuery(dev, 0x05, off, nullptr, 10, after);
                EVisionQuery(dev, 0x02, 0, nullptr, 0, nullptr);
                hid_close(dev);

                const bool verified = (afterRes >= 0) && after[0] == 0x00 && after[1] == 0x00;
                rc = verified ? 0 : 1;

                if (fp) {
                    fprintf(fp, "Win-key unlock write\n");
                    fprintf(fp, "profile=%d  offset=0x%02X  writeRes=%d\n",
                            (int)profile, (unsigned)off, wr);
                    fprintf(fp, "before +0x14..0x1D (readRes=%d):", beforeRes);
                    for (int i = 0; i < 10; i++) fprintf(fp, " %02X", region[i]);
                    fprintf(fp, "\nafter  +0x14..0x1D (readRes=%d):", afterRes);
                    for (int i = 0; i < 10; i++) fprintf(fp, " %02X", after[i]);
                    fprintf(fp, "\nVERDICT: %s\n", verified
                            ? "the two bytes now read 00 00"
                            : "NOT verified - the device kept different bytes");
                    fprintf(fp, "\nThis says nothing about the Win key itself. Section 4.1 of\n"
                                "docs/Keyboard_Protocol.md found the lock is Fn-layer hardware\n"
                                "state that this config memory does not expose. If the key is\n"
                                "still locked after this, that is the expected outcome, and the\n"
                                "'before' line above is what to write back.\n");
                }
                {
                    char dbg[160];
                    snprintf(dbg, sizeof(dbg),
                             "[unlock-winkey] profile=%d off=0x%02X writeRes=%d verified=%d",
                             (int)profile, (unsigned)off, wr, (int)verified);
                    LogDebug(dbg);
                }
            }
            if (fp) fclose(fp);
            hid_exit();
            return rc;
        }
    }

    // Headless per-zone mouse test: 8 distinct colours, one per zone, then exit.
    if (strstr(lpCmdLine, "--mouse-zones-test")) {
        LadeEinstellungen();
        static const uint8_t pal[8][3] = {
            {255,0,0},{0,255,0},{0,0,255},{255,255,0},
            {255,0,255},{0,255,255},{255,255,255},{255,128,0}
        };
        for (size_t i = 0; i < einstellungen.mouseZones.size() && i < 8; i++) {
            einstellungen.mouseZones[i].color   = { pal[i][0], pal[i][1], pal[i][2] };
            einstellungen.mouseZones[i].enabled = true;
        }
        hid_init();
        geraete.SetSteelSeriesZones();
        hid_exit();
        return 0;
    }

    // =========================================================
    // HEADLESS TEST MODE: --switch-test=<device>
    // Runs a hardware light sequence and exits without showing UI.
    // Usage: OneClickRGBMess.exe --switch-test=edge|mouse|aura|keyboard|all|aura-spectrum|all-spectrum
    // Sequence: OFF(2s) -> BLUE(4s) -> RED(4s) -> OFF(3s)
    // Additional mode: --switch-test=edge-diagnose
    // =========================================================
    const char* switchTestArg = strstr(lpCmdLine, "--switch-test=");
    if (switchTestArg) {
        const char* devName = switchTestArg + strlen("--switch-test=");

        // ---- edge-diagnose: enumerate all EVision HID interfaces + write probe ----
        if (strncmp(devName, "edge-diagnose", 13) == 0) {
            if (geraete.trockenlauf) {
                LogDebug("[dry-run] --switch-test=edge-diagnose skipped - it writes "
                         "a probe payload to the active profile");
                return 0;
            }
            hid_init();

            // Report goes next to config.json, not into the CWD. The old
            // fopen("edge_diagnose.txt") only landed somewhere useful when the
            // exe happened to be started from the repo root, and its result was
            // never checked - the very next fprintf dereferenced a possibly
            // NULL FILE*.
            std::wstring diagDir = GetAppDataPath() + L"\\docs";
            SHCreateDirectoryExW(NULL, diagDir.c_str(), NULL);
            std::wstring diagPath = diagDir + L"\\edge_diagnose.txt";
            FILE* diag = _wfopen(diagPath.c_str(), L"w");
            if (!diag) {
                LogDebug("[EVision] edge-diagnose: cannot open report file - aborted");
                hid_exit();
                return 1;
            }
            fprintf(diag, "=== OneClickRGB Edge HID Diagnose ===\n");
            fprintf(diag, "Scanning VID=0x%04X (EVision/Endorfy)...\n\n",
                    (unsigned)Devices::EVISION_VID);

            // List every interface for the EVision VID
            struct hid_device_info* all = hid_enumerate(Devices::EVISION_VID, 0);
            int ifcount = 0;
            for (auto* cur = all; cur; cur = cur->next) {
                fprintf(diag,
                    "PID=0x%04X  IfaceNo=%2d  UsagePage=0x%04X  Usage=0x%04X  Path=%s\n",
                    (unsigned)cur->product_id,
                    cur->interface_number,
                    (unsigned)cur->usage_page,
                    (unsigned)cur->usage,
                    cur->path ? cur->path : "(no path)");
                ifcount++;
            }
            hid_free_enumeration(all);
            fprintf(diag, "\n%d interface(s) found.\n", ifcount);

            // ----------------------------------------------------------------
            // Write probe: ONE write, to the one documented edge slot.
            //
            // This branch used to carry the 15-offset brute-force verbatim
            // (0x13/0x16/0x19/0x1B/0x1E in every one of the three profile
            // blocks) - the exact code that was removed from SetEVisionEdge
            // because it scribbled the 10-byte payload straight through
            // +0x14..0x1D in all three profiles, five times over at
            // overlapping positions. That is where the "04 02 00 04 02 00 04
            // 00 04 02" pattern in the live dump comes from, and it is what
            // made the Windows-key lock stick. Running the diagnose was
            // corrupting the very state it was meant to explain, in profiles
            // the user may never have selected.
            //
            // CLAUDE.md rule 2: only documented offsets. The edge payload
            // lives at profile_base+0x1E (Keyboard_Protocol.md 3.1), so the
            // probe writes there and nowhere else, in the ACTIVE profile only.
            // Payload and commit flag are identical to SetEVisionEdge - a
            // diagnose that does not reproduce the production write proves
            // nothing about the production path.
            //
            // The pre-write bytes are recorded below so the previous edge
            // state stays recoverable; a normal apply restores it anyway.
            // ----------------------------------------------------------------
            fprintf(diag, "\n--- Write probe (single write, active profile +0x1E) ---\n");
            char path[512] = {};
            hid_device* dev = OpenEVisionEdgeDev(path, sizeof(path));
            int rc = 0;
            if (!dev) {
                fprintf(diag, "ERROR: Could not open any EVision RGB interface.\n");
                rc = 2;
            } else {
                fprintf(diag, "Opened: %s\n", path);
                EVisionQuery(dev, 0x01, 0, nullptr, 0, nullptr); Sleep(25);
                uint8_t activeProfile = 0;
                EVisionQuery(dev, 0x05, 0x00, nullptr, 1, &activeProfile);
                if (activeProfile > 2) activeProfile = 0;
                uint16_t edgeOff = (uint16_t)(activeProfile * 0x40 + 0x1E);
                fprintf(diag, "Active profile index: %d  ->  edge slot 0x%02X\n\n",
                        (int)activeProfile, (unsigned)edgeOff);

                // Probe payload: STATIC BLUE, commit flag set (byte[9]=0x01),
                // same as SetEVisionEdge builds for EDGE_MODE_STATIC.
                //
                // The mode byte used to be the literal 0x04 while this comment
                // already claimed parity with EDGE_MODE_STATIC. It is not: static
                // is 0x00, and 0x04 is the legacy value NormalizeEdgeMode() maps
                // away precisely because it produced rainbow-only behaviour. So
                // the "identical to the production path" claim held for the
                // offset and the commit flag but not for the effect byte, and
                // every run of this diagnostic parked the strip on an
                // undocumented mode. Named constant, no literal.
                uint8_t testData[10] = {
                    EDGE_MODE_STATIC, EFFECT_BRIGHTNESS_MAX, 2, 0, 0, 0, 0, 255, 0, 0x01
                };

                uint8_t before[10] = {0};
                int beforeRes = EVisionQuery(dev, 0x05, edgeOff, nullptr, 10, before);
                fprintf(diag, "  before (readRes=%d):", beforeRes);
                for (int i = 0; i < 10; i++) fprintf(diag, " %02X", before[i]);
                fprintf(diag, "\n");

                int wr = EVisionQuery(dev, 0x06, edgeOff, testData, 10, nullptr);
                Sleep(10);

                // Read-back decides, not the write result: the firmware ACKs
                // writes it discards (CLAUDE.md rule 1).
                uint8_t after[10] = {0};
                int afterRes = EVisionQuery(dev, 0x05, edgeOff, nullptr, 10, after);
                fprintf(diag, "  wrote  (writeRes=%d):", wr);
                for (int i = 0; i < 10; i++) fprintf(diag, " %02X", testData[i]);
                fprintf(diag, "\n  after  (readRes=%d):", afterRes);
                for (int i = 0; i < 10; i++) fprintf(diag, " %02X", after[i]);
                fprintf(diag, "\n\n");

                bool verified = (afterRes >= 0) &&
                                after[0] == testData[0] && after[1] == testData[1] &&
                                after[2] == testData[2] && after[5] == testData[5] &&
                                after[6] == testData[6] && after[7] == testData[7];

                if (afterRes < 0) {
                    fprintf(diag, "VERDICT: read-back failed (%d) - nothing verified.\n", afterRes);
                    rc = 1;
                } else if (verified) {
                    fprintf(diag, "VERDICT: verified - 0x%02X holds the payload we sent.\n",
                            (unsigned)edgeOff);
                } else {
                    fprintf(diag, "VERDICT: MISMATCH - device kept mode=0x%02X br=%d sp=%d "
                                  "rgb=%02X%02X%02X\n",
                            after[0], after[1], after[2], after[5], after[6], after[7]);
                    for (int i = 0; i < 10; i++)
                        if (after[i] != testData[i])
                            fprintf(diag, "  byte[%d]: want %02X, got %02X\n",
                                    i, testData[i], after[i]);
                    rc = 1;
                }

                // No unlock write at 0x14 here anymore. It only existed to
                // repair what the brute-force above had just destroyed; with
                // the brute-force gone it is an unrelated side effect in a
                // diagnostic, and it was addressed to profile 0 regardless of
                // which profile is active. SetEVisionKeyboard clears the flag
                // for the active profile on every apply.
                EVisionQuery(dev, 0x02, 0, nullptr, 0, nullptr);
                hid_close(dev);

                fprintf(diag, "\nThe edge strip should now be blue. If the read-back says\n"
                              "verified but nothing lit up, the offset is right and the\n"
                              "problem is elsewhere (mode value, brightness, or wiring).\n");
            }
            fclose(diag);
            hid_exit();
            {
                char done[320];
                snprintf(done, sizeof(done),
                         "[EVision] edge-diagnose rc=%d - report: %%APPDATA%%\\OneClickRGB\\docs\\edge_diagnose.txt",
                         rc);
                LogDebug(done);
            }
            return rc;
        }

        // ---- normal switch-test mode ----
        bool doEdge     = (strncmp(devName, "edge",     4) == 0 || strncmp(devName, "all", 3) == 0);
        bool doMouse    = (strncmp(devName, "mouse",    5) == 0 || strncmp(devName, "all", 3) == 0);
        bool doAura     = (strncmp(devName, "aura",     4) == 0 || strncmp(devName, "all", 3) == 0);
        bool doKeyboard = (strncmp(devName, "keyboard", 8) == 0 || strncmp(devName, "all", 3) == 0);
        bool doSpectrum = (strstr(devName, "spectrum") != nullptr);

        // Load config so channel corrections are available
        LadeEinstellungen();

        {
            char switchDbg[128];
            snprintf(switchDbg, sizeof(switchDbg),
                     "[switch-test] mode=%s edge=%d mouse=%d aura=%d kb=%d spectrum=%d",
                     devName, (int)doEdge, (int)doMouse, (int)doAura, (int)doKeyboard, (int)doSpectrum);
            LogDebug(switchDbg);
        }

        auto hueToRgb = [](int hueDeg, uint8_t& outR, uint8_t& outG, uint8_t& outB) {
            int h = hueDeg % 360;
            if (h < 0) h += 360;
            int sector = h / 60;
            int rem = h % 60;
            int t = (rem * 255) / 60;
            int q = 255 - t;

            switch (sector) {
                case 0: outR = 255; outG = (uint8_t)t; outB = 0; break;
                case 1: outR = (uint8_t)q; outG = 255; outB = 0; break;
                case 2: outR = 0; outG = 255; outB = (uint8_t)t; break;
                case 3: outR = 0; outG = (uint8_t)q; outB = 255; break;
                case 4: outR = (uint8_t)t; outG = 0; outB = 255; break;
                default: outR = 255; outG = 0; outB = (uint8_t)q; break;
            }
        };

        // Helper: apply color to all enabled devices.
        // isOff=true  → EDGE_MODE_OFF (hardware-level off, LEDs dark)
        // isOff=false → EDGE_MODE_STATIC with supplied RGB
        auto testApply = [&](uint8_t r, uint8_t g, uint8_t b, bool isOff) {
            char step[80];
            snprintf(step, sizeof(step),
                     "[switch-test] apply rgb=(%d,%d,%d) off=%d", r, g, b, (int)isOff);
            LogDebug(step);
            hid_init();
            if (doAura)     geraete.SetAsusAura(r, g, b);
            if (doMouse)    geraete.SetSteelSeries(r, g, b);
            if (doKeyboard) geraete.SetEVisionKeyboard(r, g, b, KB_MODE_STATIC, 4, 2);
            if (doEdge) {
                uint8_t eMode = isOff ? EDGE_MODE_OFF : EDGE_MODE_STATIC;
                bool ok = geraete.SetEVisionEdge(r, g, b, eMode, 4, 2);
                char edgeRes[64];
                snprintf(edgeRes, sizeof(edgeRes),
                         "[switch-test] SetEVisionEdge result=%d", (int)ok);
                LogDebug(edgeRes);
            }
            hid_exit();
        };

        if (doSpectrum) {
            // Sequence: OFF(1.5s) -> SPECTRUM sweep (~6s) -> OFF(2s)
            LogDebug("[switch-test] phase=OFF(initial)");
            testApply(0, 0, 0, true);      Sleep(1500);

            LogDebug("[switch-test] phase=SPECTRUM(start)");
            for (int h = 0; h < 360; h += 10) {
                uint8_t sr = 0, sg = 0, sb = 0;
                hueToRgb(h, sr, sg, sb);
                char sstep[96];
                snprintf(sstep, sizeof(sstep),
                         "[switch-test] spectrum h=%d rgb=(%d,%d,%d)",
                         h, (int)sr, (int)sg, (int)sb);
                LogDebug(sstep);
                testApply(sr, sg, sb, false);
                Sleep(170);
            }

            LogDebug("[switch-test] phase=OFF(final)");
            testApply(0, 0, 0, true);      Sleep(2000);
        } else {
            // Sequence: OFF(2s) -> BLUE(4s) -> RED(4s) -> OFF(3s)
            LogDebug("[switch-test] phase=OFF(initial)");
            testApply(0, 0, 0, true);      Sleep(2000);
            LogDebug("[switch-test] phase=BLUE");
            testApply(0, 0, 255, false);   Sleep(4000);
            LogDebug("[switch-test] phase=RED");
            testApply(255, 0, 0, false);   Sleep(4000);
            LogDebug("[switch-test] phase=OFF(final)");
            testApply(0, 0, 0, true);      Sleep(3000);
        }

        LogDebug("[switch-test] done");
        return 0;  // Exit without showing any window
    }

    // ========================================================================
    // ENERGIEMANAGER - INVENTAR (Phase 4)
    //
    // Rein lesend. Kein Geraet wird geschaltet, keine Einstellung veraendert.
    // Deshalb braucht dieser Zweig weder die Probe-Instanzsperre (er fasst kein
    // HID an) noch eine --dry-run-Wache im ueblichen Sinn - trotzdem meldet er
    // unter --dry-run ausdruecklich, dass er nichts geschrieben hat, damit der
    // Bericht nicht mehrdeutig ist.
    // ========================================================================
    {
        const cli::Flag piFlag = cli::Find(lpCmdLine, "--powerinfo");
        if (piFlag.present) {
            std::wstring dir = GetAppDataPath() + L"\\docs";
            SHCreateDirectoryExW(NULL, dir.c_str(), NULL);
            const std::wstring reportPath = dir + L"\\power_inventory.txt";

            powermgr::SystemInfo sys;
            const bool sysOk = powermgr::QuerySystemInfo(sys);

            std::vector<powermgr::DeviceEntry> devs;
            std::string invErr;
            const bool invOk = powermgr::Inventory(devs, invErr);

            FILE* fp = _wfopen(reportPath.c_str(), L"w");
            if (!fp) { LogDebug("[powerinfo] cannot open report file"); return 1; }

            if (!invOk) {
                fprintf(fp, "OneClickRGB Energiemanager - Inventar\n\n"
                            "UNBEKANNT: das Geraeteinventar konnte nicht gelesen werden (%s).\n"
                            "Die Achse ist damit blind, nicht leer - es folgen keine Zahlen.\n",
                        invErr.c_str());
                fclose(fp);
                LogDebug("[powerinfo] inventory failed - UNBEKANNT reported");
                return 1;
            }

            powermgr::WriteReport(fp, sys, devs,
                                  (unsigned)(GetTickCount64() / 1000ULL));
            if (geraete.trockenlauf)
                fprintf(fp, "\n(--dry-run war gesetzt. Dieser Zweig schreibt ohnehin nichts;\n"
                            " der Hinweis steht hier, damit der Bericht nicht mehrdeutig ist.)\n");
            fclose(fp);

            char dbg[160];
            snprintf(dbg, sizeof(dbg),
                     "[powerinfo] %u Geraete inventarisiert, Systemlage %s",
                     (unsigned)devs.size(), sysOk ? "gelesen" : "UNBEKANNT");
            LogDebug(dbg);
            return sysOk ? 0 : 1;
        }
    }

    // ========================================================================
    // AUDIO-SONDE (Phase 6.1-6.3)
    //
    // Misst, ob die JVC Bassrolle eine Signal-Sense-Automatik hat. Sie steuert
    // nichts: sie gibt Toene aus, liest ueber WASAPI-Loopback zurueck, was
    // tatsaechlich hinausging, und laesst den Menschen eintragen, wann die Rolle
    // angesprungen ist. Die beiden Aussagen bleiben getrennt - GEMELDET ist,
    // was die Loopback-Messung belegt, ERKLAERT ist, was der Mensch beobachtet
    // hat (globale Konvention Paragraph 3).
    // ========================================================================
    {
        const cli::Flag apRun  = cli::Find(lpCmdLine, "--audioprobe");
        const cli::Flag apSelf = cli::Find(lpCmdLine, "--audioprobe-selftest");
        const cli::Flag apList = cli::Find(lpCmdLine, "--audioprobe-list");
        const cli::Flag apEp   = cli::Find(lpCmdLine, "--audio-endpoint");

        if (apRun.present || apSelf.present || apList.present) {
            std::wstring dir = GetAppDataPath() + L"\\docs";
            SHCreateDirectoryExW(NULL, dir.c_str(), NULL);
            const std::wstring reportPath = dir + L"\\audio_probe.txt";

            // Genau eine Aktion. Zwei gleichzeitig werden abgelehnt, statt eine
            // davon still gewinnen zu lassen - derselbe Grund wie bei den
            // kbmode- und edgemode-Bloecken.
            if (cli::CountPresent({ &apRun, &apSelf, &apList }) > 1) {
                FILE* fe = _wfopen(reportPath.c_str(), L"w");
                if (fe) {
                    fprintf(fe, "OneClickRGB Audio-Sonde\n"
                                "ABGEBROCHEN: --audioprobe, --audioprobe-selftest und\n"
                                "--audioprobe-list are mutually exclusive. Nichts wurde\n"
                                "ausgegeben und nichts gemessen.\n");
                    fclose(fe);
                }
                LogDebug("[audioprobe] more than one action flag - refused");
                return 2;
            }

            // --dry-run: die Sonde erzeugt hoerbaren Schall und oeffnet Dialoge.
            // Beides ist unter --dry-run verboten, und der Ausstieg liegt VOR
            // dem ersten Ton und VOR dem ersten Dialog, damit
            // check_dryrun_flags.ps1 unbeaufsichtigt durchlaufen kann.
            if (geraete.trockenlauf) {
                FILE* fe = _wfopen(reportPath.c_str(), L"w");
                if (fe) {
                    // Wortlaut bewusst so umbrochen, dass "no tone was emitted"
                    // und "no question was asked" jeweils GANZ auf einer Zeile
                    // stehen: check_dryrun_flags.ps1 sucht diese Saetze als
                    // Regex im Rohtext, und ein Zeilenumbruch mitten im Satz
                    // laesst die Pruefung ins Leere laufen, ohne dass sie
                    // fehlschlaegt - sie wuerde nur nichts mehr belegen.
                    fprintf(fe, "OneClickRGB Audio-Sonde\n"
                                "DRY RUN - no tone was emitted.\n"
                                "Nothing was measured and no question was asked.\n"
                                "Run without --dry-run to probe the stereo.\n");
                    fclose(fe);
                }
                LogDebug("[dry-run] --audioprobe skipped - would emit audible tones and open dialogs");
                return 0;
            }

            std::vector<audioprobe::Endpoint> eps;
            std::string epErr;
            const bool haveList = audioprobe::ListRenderEndpoints(eps, epErr);

            if (apList.present) {
                FILE* fpl = _wfopen(reportPath.c_str(), L"w");
                if (fpl) {
                    fprintf(fpl, "OneClickRGB Audio-Sonde - Wiedergabe-Endpunkte\n\n");
                    if (!haveList) {
                        fprintf(fpl, "UNBEKANNT: Endpunkte konnten nicht gelesen werden (%s)\n",
                                epErr.c_str());
                    } else if (eps.empty()) {
                        fprintf(fpl, "UNBEKANNT: kein aktiver Wiedergabe-Endpunkt gefunden\n");
                    } else {
                        for (size_t i = 0; i < eps.size(); ++i)
                            fprintf(fpl, "  [%u]%s %ls\n", (unsigned)i,
                                    eps[i].isDefault ? " (Standard)" : "          ",
                                    eps[i].name.c_str());
                    }
                    fclose(fpl);
                }
                LogDebug("[audioprobe] endpoint list written");
                return haveList ? 0 : 1;
            }

            // Endpunktwahl: ohne --audio-endpoint das Standard-Wiedergabegeraet,
            // mit, der erste Endpunkt, dessen Name den Teilstring enthaelt.
            std::wstring endpointId;
            std::wstring endpointName = L"(Standard-Wiedergabegeraet)";
            if (apEp.present && apEp.hasValue && !apEp.value.empty() && haveList) {
                const int wlen = MultiByteToWideChar(CP_UTF8, 0, apEp.value.c_str(), -1, NULL, 0);
                std::wstring want;
                if (wlen > 1) {
                    want.resize((size_t)(wlen - 1));
                    MultiByteToWideChar(CP_UTF8, 0, apEp.value.c_str(), -1, &want[0], wlen);
                }
                for (size_t i = 0; i < eps.size(); ++i) {
                    if (!want.empty() && eps[i].name.find(want) != std::wstring::npos) {
                        endpointId   = eps[i].id;
                        endpointName = eps[i].name;
                        break;
                    }
                }
                if (endpointId.empty()) {
                    FILE* fe = _wfopen(reportPath.c_str(), L"w");
                    if (fe) {
                        fprintf(fe, "OneClickRGB Audio-Sonde\n"
                                    "ABGEBROCHEN: kein Endpunkt enthaelt \"%s\".\n"
                                    "Nichts wurde ausgegeben. --audioprobe-list zeigt die Namen.\n",
                                apEp.value.c_str());
                        fclose(fe);
                    }
                    LogDebug("[audioprobe] endpoint substring did not match - refused");
                    return 2;
                }
            } else if (haveList) {
                for (size_t i = 0; i < eps.size(); ++i)
                    if (eps[i].isDefault) { endpointName = eps[i].name; break; }
            }

            FILE* fp = _wfopen(reportPath.c_str(), L"w");
            if (!fp) { LogDebug("[audioprobe] cannot open report file"); return 1; }

            SYSTEMTIME st; GetLocalTime(&st);
            fprintf(fp, "OneClickRGB Audio-Sonde (Phase 6)\n");
            fprintf(fp, "Zeit      : %04d-%02d-%02d %02d:%02d:%02d\n",
                    st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
            fprintf(fp, "Endpunkt  : %ls\n", endpointName.c_str());
            fprintf(fp, "Grenzen   : max %.0f dBFS, min %.0f Hz (hart im Code)\n\n",
                    audioprobe::Limits::kMaxDbfs, audioprobe::Limits::kMinFreqHz);

            // ---------------- Selbstprobe (Phase 6.1) ----------------------
            // Laeuft ohne Anlage und ohne Dialog. Sie beantwortet die Frage, die
            // vor jeder Messreihe steht: misst dieses Geraet ueberhaupt?
            {
                fprintf(fp, "=== SELBSTPROBE (ohne Anlage) ===\n");
                int failed = 0;

                audioprobe::ToneRequest q;
                q.endpointId = endpointId;
                q.freqHz = 1000.0; q.dbfs = -30.0; q.holdMs = 1500;
                audioprobe::ToneResult r;
                audioprobe::RunTone(q, r);
                fprintf(fp, "  Ton 1000 Hz @ -30 dBFS    -> gemessen %8.1f Hz  %6.1f dBFS  %s\n",
                        r.measuredFreqHz, r.measuredDbfs,
                        r.verified ? "verifiziert" : "NICHT verifiziert");
                if (!r.error.empty()) fprintf(fp, "        Fehler: %s\n", r.error.c_str());
                if (r.sampleRate)
                    fprintf(fp, "        Mixer: %u Hz, %u Kanaele, %u Frames ausgewertet\n",
                            r.sampleRate, r.channels, r.framesAnalyzed);
                if (!r.verified) failed++;

                audioprobe::ToneRequest qs;
                qs.endpointId = endpointId; qs.silent = true; qs.holdMs = 1500;
                audioprobe::ToneResult rs;
                audioprobe::RunTone(qs, rs);
                fprintf(fp, "  Stille                    -> gemessen %6.1f dBFS  %s\n",
                        rs.measuredDbfs,
                        rs.verified ? "verifiziert (< -80)" : "NICHT verifiziert (Fremdton?)");
                if (!rs.error.empty()) fprintf(fp, "        Fehler: %s\n", rs.error.c_str());
                if (!rs.verified) failed++;

                // Die Pegelgrenze wird an einer Anforderung geprueft, die sie
                // ueberschreitet: 0 dBFS muss auf -12 begrenzt UND gemeldet werden.
                audioprobe::ToneRequest qc;
                qc.endpointId = endpointId; qc.freqHz = 1000.0; qc.dbfs = 0.0; qc.holdMs = 800;
                audioprobe::ToneResult rc2;
                audioprobe::RunTone(qc, rc2);
                fprintf(fp, "  Grenze 0 dBFS angefordert -> benutzt  %6.1f dBFS  %s\n",
                        rc2.usedDbfs, rc2.levelClamped ? "begrenzt und gemeldet" : "NICHT begrenzt");
                if (!rc2.levelClamped || rc2.usedDbfs > audioprobe::Limits::kMaxDbfs) failed++;

                // Und an der Frequenzuntergrenze: 10 Hz muss auf 40 Hz hoch.
                audioprobe::ToneRequest qf;
                qf.endpointId = endpointId; qf.freqHz = 10.0; qf.dbfs = -40.0; qf.holdMs = 800;
                audioprobe::ToneResult rf;
                audioprobe::RunTone(qf, rf);
                fprintf(fp, "  Grenze 10 Hz angefordert  -> benutzt %8.1f Hz    %s\n",
                        rf.usedFreqHz, rf.freqClamped ? "begrenzt und gemeldet" : "NICHT begrenzt");
                if (!rf.freqClamped || rf.usedFreqHz < audioprobe::Limits::kMinFreqHz) failed++;

                fprintf(fp, "\n  Ergebnis: %d von 4 Proben fehlgeschlagen\n\n", failed);

                if (apSelf.present) {
                    fclose(fp);
                    char dbg[96];
                    snprintf(dbg, sizeof(dbg), "[audioprobe] selftest done, %d failed", failed);
                    LogDebug(dbg);
                    return failed == 0 ? 0 : 1;
                }

                // Eine Messreihe aus einem durchgefallenen Messgeraet ist keine
                // Messung, sondern eine Behauptung mit Zahlen. Also nicht fahren.
                if (failed > 0) {
                    fprintf(fp, "ABGEBROCHEN: Die Selbstprobe ist durchgefallen. Es wurde KEINE\n"
                                "Messreihe gefahren - ein Messgeraet, das sich selbst nicht\n"
                                "zurueckliest, kann ueber die Bassrolle nichts aussagen.\n");
                    fclose(fp);
                    LogDebug("[audioprobe] selftest failed - staircase not run");
                    return 1;
                }
            }

            // ---------------- Messreihe (Phase 6.2) ------------------------
            const double kLevels[] = { -60.0, -50.0, -40.0, -30.0, -20.0, -12.0 };
            const double kFreqs[]  = { 40.0, 50.0, 63.0, 80.0, 100.0, 125.0, 160.0, 1000.0 };
            const int    nLevels   = (int)(sizeof(kLevels) / sizeof(kLevels[0]));
            const int    nFreqs    = (int)(sizeof(kFreqs)  / sizeof(kFreqs[0]));
            const int    holdMs    = cli::HoldSeconds(apRun, 5, 1, 20) * 1000;

            const int go = MessageBoxW(NULL,
                L"Audio-Sonde: Messreihe fuer die Signal-Sense-Automatik.\n\n"
                L"Vorher pruefen:\n"
                L"  - Ist die Bassrolle AKTIV (eigenes Netzkabel)? Eine passive\n"
                L"    Rolle hat keine Elektronik, die etwas ausloesen koennte -\n"
                L"    dann ist die Messung sinnlos.\n"
                L"  - Lautstaerke an der Anlage herunterdrehen.\n\n"
                L"Es werden Toene von 40 bis 160 Hz plus ein Kontrollton bei\n"
                L"1 kHz ausgegeben, hoechstens -12 dBFS. Nach jeder Pegelstufe\n"
                L"werden Sie gefragt, ob die Rolle angesprungen ist.\n\n"
                L"Zwischen zwei Toenen bricht ESC ab.",
                L"OneClickRGB Audio-Sonde", MB_OKCANCEL | MB_ICONINFORMATION);
            if (go != IDOK) {
                fprintf(fp, "ABGEBROCHEN vom Benutzer vor dem ersten Ton.\n");
                fclose(fp);
                LogDebug("[audioprobe] user cancelled before first tone");
                return 4;
            }

            fprintf(fp, "=== MESSREIHE ===\n");
            fprintf(fp, "GEMELDET = Loopback-Messung. ERKLAERT = Beobachtung des Menschen.\n");
            fprintf(fp, "Die beiden werden nicht vermengt.\n\n");

            double triggerLevel = 0.0;
            double triggerFreq  = 0.0;
            bool   triggered    = false;
            bool   aborted      = false;

            for (int li = 0; li < nLevels && !triggered && !aborted; ++li) {
                fprintf(fp, "-- Pegel %.0f dBFS --\n", kLevels[li]);
                fprintf(fp, "   %-9s %-13s %-15s %s\n",
                        "Soll-Hz", "GEMELDET Hz", "GEMELDET dBFS", "Status");

                for (int fi = 0; fi < nFreqs && !aborted; ++fi) {
                    if (GetAsyncKeyState(VK_ESCAPE) & 0x8000) { aborted = true; break; }

                    audioprobe::ToneRequest q;
                    q.endpointId = endpointId;
                    q.freqHz = kFreqs[fi];
                    q.dbfs   = kLevels[li];
                    q.holdMs = holdMs;

                    audioprobe::ToneResult r;
                    audioprobe::RunTone(q, r);

                    fprintf(fp, "   %-9.0f %-13.1f %-15.1f %s%s\n",
                            kFreqs[fi], r.measuredFreqHz, r.measuredDbfs,
                            r.verified ? "verifiziert" : "NICHT verifiziert",
                            (kFreqs[fi] > 500.0) ? "  (Kontrollton)" : "");
                    if (!r.error.empty()) fprintf(fp, "        Fehler: %s\n", r.error.c_str());
                    fflush(fp);
                }

                if (aborted) break;

                wchar_t ask[512];
                swprintf_s(ask, 512,
                    L"Pegelstufe %.0f dBFS ist komplett durchlaufen\n"
                    L"(40-160 Hz plus Kontrollton 1 kHz).\n\n"
                    L"Ist die Bassrolle angesprungen?\n\n"
                    L"Ja      = ja, bei dieser Stufe\n"
                    L"Nein    = nein, naechste (lautere) Stufe\n"
                    L"Abbruch = Messreihe beenden",
                    kLevels[li]);
                const int ans = MessageBoxW(NULL, ask, L"OneClickRGB Audio-Sonde",
                                            MB_YESNOCANCEL | MB_ICONQUESTION);
                if (ans == IDCANCEL) { aborted = true; break; }
                if (ans == IDYES) { triggered = true; triggerLevel = kLevels[li]; }
            }

            // Feinsuche: welche Frequenz war es? Erst jetzt sinnvoll, weil erst
            // jetzt eine Stufe bekannt ist, bei der ueberhaupt etwas passiert.
            if (triggered && !aborted) {
                fprintf(fp, "\n-- Feinsuche bei %.0f dBFS --\n", triggerLevel);
                MessageBoxW(NULL,
                    L"Jetzt wird dieselbe Pegelstufe Frequenz fuer Frequenz\n"
                    L"wiederholt, um die ausloesende Frequenz einzugrenzen.\n\n"
                    L"Bitte die Rolle vorher wieder ausschalten bzw. in den\n"
                    L"Standby laufen lassen.",
                    L"OneClickRGB Audio-Sonde", MB_OK | MB_ICONINFORMATION);

                for (int fi = 0; fi < nFreqs && !aborted; ++fi) {
                    if (GetAsyncKeyState(VK_ESCAPE) & 0x8000) { aborted = true; break; }

                    audioprobe::ToneRequest q;
                    q.endpointId = endpointId;
                    q.freqHz = kFreqs[fi];
                    q.dbfs   = triggerLevel;
                    q.holdMs = holdMs;

                    audioprobe::ToneResult r;
                    audioprobe::RunTone(q, r);

                    wchar_t ask[320];
                    swprintf_s(ask, 320,
                        L"%.0f Hz @ %.0f dBFS wurde ausgegeben.\n"
                        L"Gemeldet: %.1f Hz, %.1f dBFS (%s)\n\n"
                        L"Ist die Rolle bei DIESEM Ton angesprungen?",
                        kFreqs[fi], triggerLevel, r.measuredFreqHz, r.measuredDbfs,
                        r.verified ? L"verifiziert" : L"NICHT verifiziert");
                    const int ans = MessageBoxW(NULL, ask, L"OneClickRGB Audio-Sonde",
                                                MB_YESNOCANCEL | MB_ICONQUESTION);

                    fprintf(fp, "   %-9.0f %-13.1f %-15.1f %-18s ERKLAERT: %s\n",
                            kFreqs[fi], r.measuredFreqHz, r.measuredDbfs,
                            r.verified ? "verifiziert" : "NICHT verifiziert",
                            ans == IDYES ? "ausgeloest" : (ans == IDNO ? "nein" : "abgebrochen"));
                    fflush(fp);

                    if (ans == IDCANCEL) { aborted = true; break; }
                    if (ans == IDYES) { triggerFreq = kFreqs[fi]; break; }
                }
            }

            // ---------------- Ergebnis -------------------------------------
            fprintf(fp, "\n=== ERGEBNIS ===\n");
            if (aborted) {
                fprintf(fp, "ABGEBROCHEN. Kein Ergebnis - UNBEKANNT, ob die Rolle eine\n"
                            "Signal-Sense-Automatik hat.\n");
                fclose(fp);
                LogDebug("[audioprobe] aborted");
                return 4;
            }
            if (!triggered) {
                fprintf(fp, "Bis -12 dBFS hat die Bassrolle NICHT reagiert.\n\n"
                            "Deutung (Confidence: mittel - eine Messung, ein Geraet):\n"
                            "Diese Rolle hat keine Signal-Sense-Automatik, oder ihre\n"
                            "Schwelle liegt oberhalb dessen, was hier zugelassen ist.\n"
                            "Ueber Cinch/Klinke ist damit nichts zu erreichen. Der\n"
                            "naechste Schritt waere ein schaltbarer Zwischenstecker,\n"
                            "kein lauterer Ton.\n\n"
                            "Phase 6.4 (Anbindung an den Energiemanager) entfaellt:\n"
                            "ohne belegte Schwelle gibt es nichts zu schalten.\n");
                fclose(fp);
                LogDebug("[audioprobe] no trigger up to -12 dBFS");
                return 1;
            }

            fprintf(fp, "ERKLAERT: Die Rolle ist bei %.0f dBFS angesprungen.\n", triggerLevel);
            if (triggerFreq > 0.0)
                fprintf(fp, "ERKLAERT: ausloesende Frequenz %.0f Hz.\n", triggerFreq);
            else
                fprintf(fp, "ERKLAERT: einzelne Frequenz nicht eingegrenzt (Feinsuche ohne Treffer).\n");
            fprintf(fp, "GEMELDET: alle Toene dieser Stufe wurden per Loopback auf\n"
                        "          Frequenz und Pegel geprueft (siehe oben).\n\n"
                        "Confidence: mittel. Eine Messung an einem Geraet, an einem Tag.\n"
                        "Vor der Nutzung in Phase 6.4 mindestens einmal wiederholen -\n"
                        "eine Schwelle, die nur einmal gesehen wurde, ist eine Beobachtung,\n"
                        "keine Kennlinie.\n");
            fclose(fp);

            char dbg[160];
            snprintf(dbg, sizeof(dbg),
                     "[audioprobe] trigger at %.0f dBFS, freq %.0f Hz", triggerLevel, triggerFreq);
            LogDebug(dbg);
            return 0;
        }
    }

    LogDebug("[mess] no known switch - nothing was done");
    if (!lpCmdLine[0])
        MessageBoxW(NULL,
                    L"Das Messwerkzeug hat kein Fenster. Es braucht einen Schalter,\n"
                    L"zum Beispiel --probe, --kbdump oder --powerinfo.\n\n"
                    L"Zum Einstellen der Farben: OneClickRGB.exe",
                    L"OneClickRGBMess", MB_OK | MB_ICONINFORMATION);
    return 2;
}
