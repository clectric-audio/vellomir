# How we work on vellomir

For Claude. The owner has set this, and it holds until they change it.

## Every commit is under clectric.audio <vellomir@clectric.audio>

That is the author and the committer, of merges too. No other address of the owner's belongs anywhere in this project.

- In a new clone, before the first commit:

      git config user.name clectric.audio && git config user.email vellomir@clectric.audio

- **Never merge on GitHub**, not with its button and not through its API (`pulls/N/merge`, auto-merge). GitHub puts the
  address of the account that is signed in on the merge, and what is public can hardly be taken back. Merge with git,
  look at the addresses, and only then push. GitHub then marks the pull request as merged by itself.

      git fetch origin && git checkout --detach origin/main
      git merge --no-ff origin/BRANCH -m "MESSAGE"
      tests/addresses.sh && git push origin HEAD:main

- `tests/addresses.sh` fails when a merge, or a commit that Claude made, is under another address. It is the first step
  of `tests/run_tests.sh` too.

## The .rfm1 and the .fwsc change in lockstep

`vellomir.rfm1`, for RemoteFM1, and `vellomir.fwsc`, for an FM-1 itself, are the same instrument. It is written once, in
`app/`, and the build makes both files from that code.

- **A change goes into both or into neither.** What an FM-1 cannot do, the `.rfm1` does not get either. When one of them
  needs another way to the same result, both ways come at once.
- Both are made from the same commit, with the same version, and are in the same release. There is never a release with
  only one of them: `tools/release.sh` makes both, or none.
- The code tells them apart only where the player hears, sees and can do the same with both. `tests/lockstep.sh` has the
  list of these places, and fails when there is another one. It is a step of `tests/run_tests.sh` too.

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
5. Once the release is public, Claude merges its pull request into `main`, with git, as above. Never before: the site
   goes live with it, and its buttons would ask for files that nobody can get yet.
6. Claude checks that GitHub has put the new site live, looks at it where it can open it, downloads both files as a
   visitor would, and says in plain words how it went, and what only the owner can do next.

The details and the reasons are in [docs/REMOTEFM1.md](docs/REMOTEFM1.md), "Making a release". What is public is never
changed: a mistake in 1.1.0 is put right in 1.1.1.
