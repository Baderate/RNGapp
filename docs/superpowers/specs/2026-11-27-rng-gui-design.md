# RNGapp GUI design (approved 2026-11-27)

The user approved native Win32 and requested implementation in D:\VS\VSfiles\RNGapp. The original RoadNetworkGeneration project must remain byte-for-byte unchanged.

## Approach
Use Windows common controls and IFileOpenDialog; no Qt/MFC dependency. Qt adds deployment dependencies; MFC adds a framework/component requirement. Reuse copied C++ algorithms. Preserve independent per-file reading/preprocessing, common-grid rasterization, 0.2 m cells, 5x5 closing, skeleton/topology rules and 0.1 m geometry simplification.

## Behavior
CSV drag/drop and multi-file selection add to a deduplicated list showing names and paths. Remove selected files or clear all. Select an output folder, show its full path, and open it in Explorer. A worker thread processes a snapshot of inputs; mutation and repeated starts are disabled while running. Main-thread messages show stage/status, bounded diagnostic log and actual current-run outputs. Closing during a run is blocked with explanatory status, avoiding unsafe thread termination.

All 14 existing named outputs go directly into the selected folder, including the topology SVG currently hardcoded inside topology.cpp. Existing named outputs are replaced on a new run; unrelated files are untouched. Use a per-run staging directory before publishing results, so old files are not reported as new results. Reject an output destination colliding with any selected input. Malformed/unreadable/empty files fail the run with file and line details; no file is silently omitted. Error handling and Unicode path plumbing may change, not data filtering or algorithms.

## Files and boundaries
pipeline.h/cpp owns RunGeneration(files, output, progress), stage orchestration, lifetime management, output publication, errors. gui.cpp owns wWinMain, controls, dialogs, worker lifetime and progress messages. CSVRead.cpp and resultoutput.cpp use filesystem paths from UTF-8. topology.cpp no longer writes a hardcoded SVG; pipeline calls its existing SVG serializer. Project keeps original project identity with Windows subsystem and UTF-8 compilation.

## Validation
Build Debug/Release x64. Compare 14 output hashes against freshly executed original source copies using original three inputs. Exercise missing/malformed/empty CSV, Chinese paths, per-file trajectory isolation, unwritable/colliding output, and actual GUI controls. Hash original source/project files before and after. Deliver source, executable and Chinese usage/build instructions.
