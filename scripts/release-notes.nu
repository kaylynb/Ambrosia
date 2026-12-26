# Drafts Markdown release notes for a tag from the commits since the previous tag. Run it through
# the build tool: `nu x.nu release-notes v0.0.5`. By default it writes
# .github/release-notes/v0.0.5.md; `--stdout` prints the draft instead.

const ROOT = path self ..
const DIRECTORY = $ROOT | path join ".github" "release-notes"
const TAG_PATTERN = '^v[0-9]+\.[0-9]+\.[0-9]+(-[A-Za-z0-9]+([.-][A-Za-z0-9]+)*)?$'

def main [
    tag: string                  # the release tag, such as v0.0.5
    --from: string               # previous tag (default: the latest tag before the target)
    --stdout                     # print the draft instead of writing it
    --force                      # replace an existing notes file
] {
    cd $ROOT
    if $tag !~ $TAG_PATTERN {
        fail $"($tag) is not a release tag such as v0.0.5"
    }

    let target = try-git ["rev-parse" "--verify" "--quiet" ("refs/tags/" + $tag + "^{commit}")]
    let tagExists = $target.exit_code == 0
    let end = if $tagExists { $tag } else { "HEAD" }
    let endName = if $tagExists { $tag } else { "HEAD" }

    let previous = if $from != null {
        let found = try-git ["rev-parse" "--verify" "--quiet" ("refs/tags/" + $from + "^{commit}")]
        if $found.exit_code != 0 {
            fail $"no tag ($from)"
        }
        $from
    } else {
        let start = if $tagExists { $tag + "^" } else { "HEAD" }
        let found = try-git ["describe" "--tags" "--abbrev=0" "--match" "v[0-9]*" $start]
        if $found.exit_code != 0 {
            fail $"no release tag before ($tag); pass --from <tag>"
        }
        $found.stdout | str trim
    }

    let ancestor = try-git ["merge-base" "--is-ancestor" $previous $end]
    if $ancestor.exit_code != 0 {
        fail $"($previous) is not an ancestor of ($end)"
    }

    let range = $"($previous)..($endName)"
    let hashes = git-output ["rev-list" ($previous + ".." + $end)] | lines | where {|line| not ($line | is-empty) }
    if ($hashes | is-empty) {
        fail $"no commits between ($previous) and ($endName)"
    }
    let commits = $hashes | each {|hash| read-commit $hash }
    let count = $commits | length

    let details = $commits | each {|commit|
        mut lines = [$"### ($commit.short): ($commit.subject)"]
        if not ($commit.body | is-empty) {
            $lines ++= ["", $commit.body]
        }
        if not ($commit.stat | is-empty) {
            $lines ++= ["", "```text", $commit.stat, "```"]
        }
        $lines | str join "\n"
    } | str join "\n\n"

    mut draft = [
        $"<!-- Draft release notes for ($tag) from ($range), ($count) commits."
        "     Rewrite the highlights and changes, and remove the reference below."
        "     The publish workflow posts this file as the GitHub release body. -->"
        ""
        "## Highlights"
        ""
        "- "
        ""
        "## Changes"
        ""
        ...($commits | each {|commit| "- " + $commit.subject })
        ""
        "<details>"
        $"<summary>Commits and files \(($range), ($count) commits, reference\)</summary>"
        ""
        $details
        ""
        "</details>"
    ]

    let repo = repo-url
    if $repo != null {
        $draft ++= ["", $"**Full changelog:** ($repo)/compare/($previous)...($tag)"]
    }

    let text = ($draft | str join "\n" | str trim --right) + "\n"
    if $stdout {
        print -n $text
        return
    }

    let relative = $".github/release-notes/($tag).md"
    let path = $DIRECTORY | path join $"($tag).md"
    if ($path | path exists) and not $force {
        fail $"($relative) exists; edit it, or pass --force to replace it"
    }
    if not ($DIRECTORY | path exists) {
        mkdir $DIRECTORY
    }
    $text | save -f $path
    print $"Wrote ($relative) from ($range), ($count) commits"
}

# Reads the parts of a commit the draft shows.
def read-commit [hash: string] {
    {
        short: (git-output ["rev-parse" "--short" $hash] | str trim)
        subject: (git-output ["show" "-s" "--format=%s" $hash] | str trim)
        body: (git-output ["show" "-s" "--format=%b" $hash] | str trim)
        stat: (git-output ["show" "--stat" "--format=" "--no-color" $hash] | str trim)
    }
}

# The GitHub repository URL from origin, for the compare link, or null when origin is elsewhere.
def repo-url [] {
    let found = try-git ["remote" "get-url" "origin"]
    if $found.exit_code != 0 {
        return null
    }
    let url = $found.stdout | str trim
        | str replace --regex '^git@github\.com:' 'https://github.com/'
        | str replace --regex '^ssh://git@github\.com/' 'https://github.com/'
        | str replace --regex '\.git$' ''
    if $url =~ '^https://github\.com/[^/]+/[^/]+$' { $url } else { null }
}

def git-output [args: list<string>] {
    let result = ^git ...$args | complete
    if $result.exit_code != 0 {
        fail $"git ($args | str join ' ') failed: ($result.stderr | str trim)"
    }
    $result.stdout
}

def try-git [args: list<string>] {
    ^git ...$args | complete
}

def fail [message: string] {
    print -e $"release-notes: ($message)"
    exit 1
}
