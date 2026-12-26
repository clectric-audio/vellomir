# How we work on vellomir

For Claude. The owner has set this, and it holds until they change it.

## A release: Claude drafts it, the owner publishes it

1. Claude puts everything on a branch, with a pull request into `main` that stays open for now, and runs every test.
2. Claude starts the workflow "release" on that branch, with the new version. It leaves a draft. The files in it have to
   be the same, byte for byte, as the ones that `tools/release.sh` makes from the same commit.
3. Claude gives the owner the link to edit the draft, says in a line or two what is new, and gives these steps:
   1. Open the link in a browser where you are signed in to GitHub.
   2. Scroll down. "Set as the latest release" is ticked and "Set as a pre-release" is not. Change nothing else.
   3. Press "Publish release".
4. The owner publishes. Claude never does, not in any other way either. What goes on the branch after the draft is not
   in the release: when it would change the files, Claude makes the draft again first, and says so.
5. Once the release is public, Claude merges its pull request, with a merge commit. Never before: the site goes live
   with it, and its buttons would ask for files that nobody can get yet.
6. Claude looks at the site, downloads both files from it as a visitor would, and says in plain words how it went, and
   what only the owner can do next.

The details and the reasons are in [docs/REMOTEFM1.md](docs/REMOTEFM1.md), "Making a release". What is public is never
changed: a mistake in 1.1.0 is put right in 1.1.1.
