# git

A modular local Git library in pure Blood (`caps: [.Env, .Fs]` for `walk` monotonicity; library functions need at most `std.sys.Fs`, no own FFI (`diff` and `walk` declare `ffi` and carry `allow_ffi: true`), zero `unsafe`, zero
shell-outs). Every filesystem operation declares granular `needs { std.sys.Fs }`, pure decoders
require no capabilities, and malformed or oversized inputs fail closed with typed errors.

## Modules

| Namespace | Files | Scope |
|---|---|---|
| `git` | `oid.blood`, `repo.blood`, `worktrees.blood` | `Oid` (SHA-1 & SHA-256), `ObjectFormat`, `ObjectKind`, `Error`, `Repo`, `discover`, `open`, `open_bare`, `Repo.object_format`, `Repo.worktrees` |
| `git.index` | `index/{format,parse,repo}.blood` | Bounded SIMD `.git/index` v2–v4 reader (SHA-1 & SHA-256, v4 prefix compression, optional OID/`mtime_ns`/`TREE` cache-tree capture, zero extra cost when path-only) |
| `git.pack` | `pack.blood` | `.idx` v2 + `.pack` v2/v3 reader (`OBJ_OFS_DELTA`, `OBJ_REF_DELTA`), `apply_delta`, bounded depth/cycle checks, sliding read window for large packs, base cache |
| `git.object` | `object.blood`, `write.blood` | Loose object writes (blobs, trees and commits), loose + packed `Store`, header probing, blob/tree/commit/tag parsers, abbreviated OID prefix resolution |
| `git.refs` | `refs.blood` | Loose refs, `packed-refs`, symbolic refs (cycle-bounded), worktree-aware per-worktree vs common refs |
| `git.rev` | `rev.blood` | `rev_parse` (`@`, 6-rule ref lookup, OID prefix, `~N`, `^N`, `^{type}`, `rev:path`), `Walk` (`CommitDate`, `Topo`, `--first-parent`, `A..B`, `A...B`), `merge_base` |
| `git.diff` | `diff.blood` | Tree-to-tree (skipping unchanged subtrees), tree-to-index, index-to-worktree (racy-git safe), blob diff & unified patch rendering via `pkg/diff` |
| `git.status` | `status.blood` | Staged, unstaged, unmerged conflicts, untracked (`-uall` / `-unormal`), and `.gitignore` / `.git/info/exclude` via `pkg/walk`'s pure `walk.Ignore` |

## Usage

### Tracked files (index-only, zero worktree `stat` / `readdir`)

```blood
let files: Vec<str> = git.index.tracked_under(cwd, git.index.Options.default())?

// Byte-preserving listing (e.g. `bfd --tracked`)
let (repo, ix): (git.Repo, git.index.Index) = git.index.open_with(cwd, git.index.Options.all())?
let slab: [u8] = ix.path_slab()
for l in ix.list(repo.prefix, git.index.Options.all()) {
    let path: [u8] = l.path_in(slab)
}
```

### Objects, refs, revision traversal, diffs, and status

```blood
let repo: git.Repo = git.open(".")?
let store: git.object.Store = git.object.Store.open(repo)?

let head: git.Oid = git.rev.rev_parse(repo, mut store, "HEAD")?
let walk: git.rev.Walk = git.rev.Walk.new(git.rev.WalkOptions { max_count: 10u64 })
walk.push(head)
let commits: Vec<git.rev.Entry> = walk.walk(mut store)?

let entries: Vec<git.status.Entry> = git.status.status(repo, git.status.Options.default())?
```

## Limits & non-goals

- Only the object database is writable. Refs, indexes and working trees are read-only; no network/transport protocol (a future `pkg/git/transport/package.blood`
  can layer transport independently when needed).
- Index extensions: optional uppercase extensions are skipped (with `TREE` cache-tree decoded on demand when `include_oids: true`); mandatory split-index (`link`) and
  sparse-directory (`sdir`) extensions are refused fail-closed with `git.index.Error.UnsupportedExtension`.
- Pack indexes: `.idx` v2 (32-bit and 64-bit offsets); legacy `.idx` v1 and multi-pack-index
  (`multi-pack-index`) are not yet implemented.
- Ref storage: loose refs and `packed-refs`; `reftable` is not yet implemented.