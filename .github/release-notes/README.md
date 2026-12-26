# Release notes

The publish workflow posts `.github/release-notes/<tag>.md` as the GitHub release body when the
file exists. Write the notes for a tag and commit them to the default branch before running
**Publish verified desktop builds**. If no file exists for the tag, the workflow falls back to
GitHub's generated notes.

`nu x.nu release-notes vX.Y.Z` writes a draft to `.github/release-notes/vX.Y.Z.md` from the commits
since the previous tag. It lists the commit subjects under **Changes**, and puts each commit's body
and changed-file stats under a collapsed reference. Rewrite the highlights and changes into the
finished notes and remove the reference.

- `--stdout` prints the draft instead of writing it.
- `--from <tag>` sets the previous tag to compare against.
- `--force` replaces an existing notes file.

The file is Markdown, so headings, lists, links and images work as on GitHub.
