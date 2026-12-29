# Provenance and public snapshot

This release preserves the authored source and research snapshot at local
checkpoint 9150e06, plus publication-only documentation and local resource
extraction/package helpers. The original working project, Git history,
diagnostic artifacts and files are unchanged.

The original Dell installer and scanner bundle, directly extracted vendor
tables and Dell icon are omitted. Users must provide their own authorized
local copies. The original-file inventory lists paths/functions, not the
files themselves. Resources required by the new printer and scanner
builds are copied or extracted only locally and are excluded by .gitignore.

Historical diagnostic scripts, notes and fixture generators are included
where authored by the project. User-specific paths, job metadata and network
addresses have been replaced with example values. The source history is
summarized in DEVELOPMENT_MILESTONES.md; original Git objects are not copied
to prevent accidental publication of historic assets.

Legacy packaging tools such as package-macos.sh are kept as research records:
they expect the old local Originals directory and original printer icon, may
package the earlier fail-closed print/fax stubs, and are not recommended for
installation. The local scanner-only builder and combined native printer
builder supersede these tools for new users. No final integrated installer
or physical release certification is claimed.
