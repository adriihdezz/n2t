#!/usr/bin/env bash
# Run the workflow shell bodies offline with local release and history fixtures.
set -euo pipefail
workflow=$(cd "$(dirname "$0")/.." && pwd)/.github/workflows/release.yml
work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT
cd "$work"
step() {
    awk -v id="$1" '
        $0 == "        id: " id { found = 1 }
        found && /        run: \|/ { body = 1; next }
        body && /^ *[^ ]/ && !/^          / { exit }
        body { print substr($0, 11) }' "$workflow"
}
step nightly > nightly.sh
step version > version.sh
step complete > complete.sh
GITHUB_SHA=$(printf 'a%.0s' {1..40})
prior=$(printf 'b%.0s' {1..40})
GITHUB_REPOSITORY=fixture/repo GITHUB_RUN_ID=7 GITHUB_API_URL=offline GH_TOKEN=
GITHUB_OUTPUT=$work/output RUNNER_TEMP=$work N2T_BINARY_DIR=$work
archives=(n2t-{,runtime-}linux-{x86_64,aarch64}-{gnu,musl}.tar.gz)
published=(n2t-source.zip{,.sha256} n2t{,.sha256})
expected=()
for file in "${archives[@]}"; do
    echo "$file" > "$file"
    hash=$(sha256sum < "$file")
    expected+=("${file%.tar.gz}-${hash%% *}.tar.gz")
done
[[ ${#expected[@]} == 8 ]]
for file in "${published[@]}"; do echo "$file" > "$file"; done
listing() {
    local f hash
    for f in "$@"; do
        hash=$(sha256sum < "$f")
        printf '%s\tsha256:%s\n' "${f##*/}" "${hash%% *}"
    done | jq -Rn '[inputs | split("\t") | {name:.[0], state:"uploaded", digest:.[1]}]'
}
api=repos/$GITHUB_REPOSITORY
live='{"id":15,"tag_name":"nightly","draft":false,"published_at":"2026-01-01T00:00:00Z"}'
curl() {
    local file=${@: -2:1} url=${!#}
    if [[ $url == "$GITHUB_API_URL/$api/releases/tags/nightly" ]]; then
        echo lookup >> "$log"
        if [[ $scenario == fresh || $scenario == stray ]]; then
            echo 404
        else
            echo "$live" > "$RUNNER_TEMP/nightly.json"
            echo 200
        fi
        return
    fi
    [[ $* == *"Content-Type: application/octet-stream"*"--request POST --upload-file $file $url" &&
       $url == "https://uploads.github.com/$api/releases/20/assets?name=${file##*/}" &&
       -d $remote && ! -e $remote/${file##*/} ]] || exit 1
    if [[ $scenario == swap && $file == n2t ]] && ! grep -Fxq retry "$log"; then
        echo retry >> "$log"
        return 22
    fi
    cp "$file" "$remote/"
}
gh() {
    case "$*" in
        "api $api/git/ref/heads/main --jq .object.sha")
            echo main >> "$log"
            if { [[ $scenario == stale ]] && grep -Fxq verify "$log"; } ||
               { [[ $scenario == advanced ]] && grep -Fxq publish "$log"; }; then
                echo "$prior"
            else
                echo "$GITHUB_SHA"
            fi ;;
        "api --paginate $api/releases?per_page=100 --jq "*)
            echo list >> "$log"
            if [[ $scenario == swap ]]; then
                jq -r "${!#}" <<< "[$live,{\"id\":16,\"tag_name\":\"nightly\",\"draft\":true},
                    {\"id\":17,\"tag_name\":\"v2\",\"draft\":true}]"
            else
                echo '[]' | jq -r "${!#}"
            fi ;;
        "api --method DELETE $api/releases/16") echo orphan >> "$log" ;;
        "api $api/git/matching-refs/tags/nightly")
            echo refs >> "$log"
            if [[ $scenario == stray ]]; then echo '[{"ref":"refs/tags/nightly"}]'; else echo '[]'; fi ;;
        "api --method POST $api/releases $fields -F draft=true")
            echo draft >> "$log"
            mkdir "$remote"
            echo '{"id":20,"tag_name":"nightly","draft":true,
                "upload_url":"https://uploads.github.com/repos/fixture/repo/releases/20/assets{?name,label}"}' ;;
        "api $api/releases/20")
            if [[ $scenario == swap ]] && ! grep -Fxq cleared "$log"; then
                echo '{"draft":true,"assets":[{"name":"n2t","id":73,"state":"starter","size":0}]}'
                return
            fi
            echo verify >> "$log"
            listing "$remote"/* | jq --arg scenario "$scenario" --arg archive "${expected[0]}" '
                if $scenario == "corrupt" then (.[] | select(.name == $archive)).digest = "wrong"
                elif $scenario == "bad-launcher" then (.[] | select(.name == "n2t")).digest = "wrong"
                elif $scenario == "unfinished" then (.[] | select(.name == "n2t.sha256")).state = "starter"
                else . end | {id:20, draft:true, assets:.}' ;;
        "api --method DELETE $api/releases/assets/73") echo cleared >> "$log" ;;
        "api --method PATCH $api/git/refs/tags/nightly -f sha=$GITHUB_SHA -F force=true") echo tag >> "$log" ;;
        "api --method DELETE $api/releases/15") echo delete-old >> "$log" ;;
        "api --method PATCH $api/releases/20 $fields -F draft=false -f make_latest=true")
            echo publish >> "$log"
            if [[ $scenario == lost ]]; then return 1; fi
            echo '{"id":20,"tag_name":"nightly","draft":false,"published_at":"2026-01-02T12:00:15Z"}' ;;
        "api $api/releases/20 --jq .draft") echo check-live >> "$log"; echo false ;;
        "api --method DELETE $api/releases/20") echo cleanup >> "$log" ;;
        *) echo "Unexpected gh $*" >&2; exit 1 ;;
    esac
}
check_nightly() (
    scenario=$1 result=$2
    shift 2
    RUNNER_TEMP=$work/$scenario
    mkdir "$RUNNER_TEMP"
    remote=$RUNNER_TEMP/assets log=$RUNNER_TEMP/events
    GITHUB_OUTPUT=$RUNNER_TEMP/output
    date() { [[ $1 == -u ]] && echo '2026-01-02 12:00:00'; }
    fields="-f tag_name=nightly -f target_commitish=$GITHUB_SHA -f name=Nightly"
    fields+=" -f body=Built from $GITHUB_SHA on main (2026-01-02 12:00:00 UTC). -F prerelease=false"
    set +e
    (set -e; source nightly.sh) > "$RUNNER_TEMP/stdout"
    status=$?
    set -e
    diff -u <(printf '%s\n' "$@") "$log"
    if [[ $result == failure ]]; then
        [[ $status != 0 ]]
    else
        [[ $status == 0 ]]
    fi
    if [[ $result == current ]]; then
        [[ $(<"$GITHUB_OUTPUT") == current=true ]]
        grep -Fxq '2026-01-02T12:00:15Z' "$RUNNER_TEMP/stdout"
    else
        [[ ! -s $GITHUB_OUTPUT ]]
    fi
    if [[ -d $remote ]]; then
        assets=("$remote"/*)
        [[ ${#assets[@]} == 12 ]]
        for i in "${!archives[@]}"; do cmp "${archives[i]}" "$remote/${expected[i]}"; done
        for file in "${published[@]}"; do cmp "$file" "$remote/$file"; done
    fi
)
check_nightly fresh current main list lookup draft verify main refs publish main
check_nightly swap current main list orphan lookup draft retry cleared verify main tag delete-old publish main
for scenario in corrupt bad-launcher unfinished; do
    check_nightly "$scenario" failure main list lookup draft verify cleanup 2> rejected
    grep -q 'conflicting release asset:' rejected
done
check_nightly stale skipped main list lookup draft verify main cleanup
check_nightly advanced skipped main list lookup draft verify main tag delete-old publish main
check_nightly stray failure main list lookup draft verify main refs cleanup
check_nightly lost failure main list lookup draft verify main tag delete-old publish check-live

echo '{".":"1.0.0"}' > .release-please-manifest.json
gh() {
    case "$*" in
        *releases/tags/v1.0.0)
            jq -n --arg date "$publication" '{id:42, tag_name:"v1.0.0", draft:false, published_at:$date, assets:[]}' ;;
        *actions/runs/7/jobs*)
            echo '{"jobs":[{"steps":[{"name":"Run Release Please","started_at":"2026-01-02T00:00:00Z",
                "completed_at":"2026-01-02T00:01:00Z","conclusion":"failure"}]}]}' ;;
        *) exit 1 ;;
    esac
}
git() {
    case "$*" in
        *ls-remote*) printf '%s\trefs/tags/v1.0.0\n' "$prior" ;;
        rev-list*) echo "$merge" ;;
        show*) cat .release-please-manifest.json ;;
        *) exit 1 ;;
    esac
}
CREATED=false merge=$prior publication=2026-01-01T00:00:30Z
(source version.sh)
[[ ! -s $GITHUB_OUTPUT ]]
publication=2026-01-02T00:00:30Z merge=$GITHUB_SHA
(source version.sh)
[[ ! -s $GITHUB_OUTPUT ]]
merge=$prior
(source version.sh)
grep -Fxq "commit=$prior" "$GITHUB_OUTPUT"
grep -Fxq 'release_id=42' "$GITHUB_OUTPUT"

BUILD_SHA=$prior VERSION_TAG=v1.0.0 RELEASE_ID=42 TAG_OBJECT=$prior
git() { [[ $* == 'rev-parse HEAD' ]] && echo "$BUILD_SHA"; }
listing "${archives[@]}" "${published[@]}" |
    jq '{id:42, tag_name:"v1.0.0", draft:false, assets:.}' > complete.json
jq '(.assets[] | select(.name == "n2t")) |= {name, state:"starter", size:0, id:73}' complete.json > starter
gh() {
    case "$*" in
        *releases/tags/v1.0.0) cat release.json ;;
        *git/ref/tags/v1.0.0*)
            if [[ -f moved && -f checked ]]; then echo "$GITHUB_SHA"; else echo "$prior"; fi
            touch checked ;;
        "api --method DELETE repos/fixture/repo/releases/assets/73") echo delete >> actions ;;
        *) exit 1 ;;
    esac
}
curl() {
    [[ $* == *"--request POST --upload-file n2t https://uploads.github.com/repos/fixture/repo/releases/42/assets?name=n2t" ]]
    echo upload >> actions
    cp complete.json release.json
}
for change in '(.assets[] | select(.id == 73)).size = 1' \
              '.assets += [.assets[] | select(.id == 73)]' \
              '(.assets[] | select(.id == 73)).state = "uploaded"' '.'; do
    jq "$change" starter > release.json
    if [[ $change == . ]]; then touch moved; fi
    rm -f checked
    set +e
    (set -e; source complete.sh) 2> rejected
    status=$?
    set -e
    [[ $status != 0 && ! -e actions ]]
done
rm moved
(source complete.sh)
[[ $(<actions) == $'delete\nupload' ]]
