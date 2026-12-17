/*****************************************************************************
 * Crash reporting for the x265 CLI (Mod by Rafmib)
 *
 * When the process crashes (access violation, illegal instruction, stack
 * overflow, abort(), uncaught C++ exception...), a short report is written to
 * stderr and, when --log-file is set, appended to the log file: exception
 * code, faulting module+offset, frames encoded so far, version and a short
 * stack. Without --log-file the report goes to <input>.crash.log, next to
 * the source; when the input is not a regular file (stdin) or that folder is
 * not writable, next to the output file, else in the temp folder.
 * On Windows a minidump is also written: next to the log file when there is
 * one, else in the same place as the report.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *****************************************************************************/

#ifndef X265_CRASHHANDLER_H
#define X265_CRASHHANDLER_H

#include <stdint.h>

/* Install the handlers. Call once, early in main(). argv is kept for the
 * report (POSIX only: Windows reads the command line itself). */
void crashHandlerInstall(int argc, char** argv);

/* Remember where to append the report and where to put the crash files.
 * All are UTF-8; any may be NULL or empty. */
void crashHandlerSetFiles(const char* logfn, const char* inputfn, const char* outputfn);

/* Record progress so the report can say how far the encode got. */
void crashHandlerNoteFrame(uint32_t frameNum, uint32_t totalFrames);

#endif // X265_CRASHHANDLER_H
