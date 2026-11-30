# RNGapp UI refresh

Approved direction: borrow SDSC Hub's gray-blue background, blue primary action,
grouped workflow, white tables and dark log, retaining native Win32.

- [x] Update visual resources and owner-drawn buttons; preserve keyboard focus and disabled states.
- [x] Compact input/output sections; give results more width than diagnostics; maintain 600 DIP layout.
- [x] Build Debug/Release x64, run existing core/integration regression, inspect real window.

Only GUI and layout files change; algorithm/pipeline and reference data remain intact.
