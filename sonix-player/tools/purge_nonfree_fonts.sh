#!/usr/bin/env bash
# Removes the fonts that are not free to redistribute from the WHOLE git
# history: FOT-Rodin (Fontworks), Bookerly (Amazon / Dalton Maag) and MiSans
# (Xiaomi). The current tree already ships open replacements (Noto Sans
# SC/JP/Arabic/Thai, Literata); this takes the old files out of every past
# commit too.
#
#   sonix-player/tools/purge_nonfree_fonts.sh [/path/to/repo]
#
# Run it after committing your work. It never touches the repo you point it
# at: it clones that repo into a new folder, rewrites the clone, checks it and
# prints the push commands for you to run. Every commit hash changes, so
# anyone with a clone has to re-clone afterwards.
#
# Matching is by exact file content (blob id), not by name: default.otf and
# bold.otf now hold Noto Sans SC under the same names, and those stay.

set -euo pipefail

SRC="${1:-$(git -C "$(dirname "$0")" rev-parse --show-toplevel)}"
WORK="$(mktemp -d "${TMPDIR:-/tmp}/ribbon-purge.XXXXXX")"
BLOBS=(
	30e37935666e598c58cd8a99896c5d28ffc81cbd # MiSans Arabic Bold   arabic-bold.otf
	90513bba8e12bb213040ab06c6c7dbbbb64082e8 # MiSans Arabic        arabic.otf
	bcba3f8380eb444dfdfa458eb33a23cbaf7194d4 # MiSans Bold          bold.otf
	149f52bf052fdf523570f9e0263169a2acb25dbc # MiSans Regular       default.otf
	0674551478aecae78f9f16bd861511c3f77dc33d # Bookerly Bold
	1da55cb6292b0b60ad626394647fcc0fe196560a # Bookerly Bold Italic
	68c9a8154041f0276d4b7b8eaf3070db05122583 # Bookerly Italic
	62350ddccf058586445ec1ae3f8a1bf597857ab6 # Bookerly Regular
	ea4101473f230d0d22682fca1b3615cd1e7e8fa9 # FOT-Rodin DB         japanese-bold.otf
	8db2277d78bfcbd05f3d77acdc2ef8ac042b8e4b # FOT-Rodin M          japanese.otf
	db98c2e2d8c865004db160d462dffb2728ee18d4 # MiSans Thai Bold     thai-bold.otf
	6b34b3cecb486835a3c0c6487be07cf128838475 # MiSans Thai          thai.otf
)

if ! git -C "$SRC" diff --quiet HEAD -- 2>/dev/null || [ -e "$SRC/.git/MERGE_HEAD" ]; then
	echo "Commit (or stash) your changes in $SRC first: the purge works from commits." >&2
	exit 1
fi

echo "Cloning $SRC into $WORK/repo ..."
git clone --quiet --no-local "$SRC" "$WORK/repo"
cd "$WORK/repo"
# Every branch of the source, not only the checked-out one.
git for-each-ref --format='%(refname)' refs/remotes/origin | while read -r ref; do
	name="${ref#refs/remotes/origin/}"
	[ "$name" = HEAD ] && continue
	git show-ref --verify --quiet "refs/heads/$name" || git branch --quiet "$name" "$ref"
done

# GitHub's release tags too: a tag left pointing at an old commit keeps the
# old files reachable there, whatever the branches say.
GITHUB_URL="${RIBBON_GITHUB_URL:-https://github.com/Drane22/Ribbon-UI.git}"
# And its branches: one that exists only there would keep them alive too.
if git fetch --quiet --tags "$GITHUB_URL" '+refs/heads/*:refs/remotes/github/*'; then
	git for-each-ref --format='%(refname)' refs/remotes/github | while read -r ref; do
		name="${ref#refs/remotes/github/}"
		git show-ref --verify --quiet "refs/heads/$name" || git branch --quiet "$name" "$ref"
	done
	git for-each-ref --format='%(refname)' refs/remotes/github | xargs -r -n1 git update-ref -d
else
	echo "Could not fetch from $GITHUB_URL; only the local branches and tags are rewritten." >&2
fi

# Upstream Sonix's tags, fetched by accident while merging v1.3.3: not this
# fork's, and not to be pushed to it.
git tag -d v1.3.2 v1.3.2-pre v1.3.3 upstream-v1.3.3 >/dev/null 2>&1 || true

PATTERN="$(printf '%s\n' "${BLOBS[@]%% *}" | paste -sd'|' -)"
export PATTERN
echo "Rewriting history (this takes a while) ..."
FILTER_BRANCH_SQUELCH_WARNING=1 git filter-branch --force --prune-empty \
	--index-filter 'git ls-files -s | grep -E "$PATTERN" | cut -f2- | tr "\n" "\0" | xargs -0 -r git rm --cached --quiet --' \
	--tag-name-filter cat -- --branches --tags

# Drop the backup refs and the old objects, then prove nothing is left.
git for-each-ref --format='%(refname)' refs/original | xargs -r -n1 git update-ref -d
git remote remove origin
git reflog expire --expire=now --all
git gc --quiet --prune=now --aggressive
left=0
for b in "${BLOBS[@]}"; do
	if git cat-file -e "${b%% *}" 2>/dev/null; then
		echo "still present: $b" >&2
		left=1
	fi
done
[ "$left" = 0 ] || { echo "Purge incomplete; nothing to push." >&2; exit 1; }

echo
echo "Clean. Rewritten repo: $WORK/repo"
echo "Check it, then push it over GitHub's history yourself:"
echo
echo "  cd $WORK/repo"
echo "  git remote add origin $GITHUB_URL"
echo "  git push --force --all origin"
echo "  git push --force --tags origin"
echo
echo "Afterwards re-clone your working copy. GitHub can keep cached views of old"
echo "commits for a while; its support can clear them on request."
