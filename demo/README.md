# Demo

Sample files and `load` scripts. Host paths in `incp`, `outcp` and `load`
are relative to the directory the program is started from, so start it
here:

```
cd demo
../build/zos_fs demo.dat
```

Then run a script, e.g. `load all.load`, or type commands by hand.

| Script         | Shows                                                    |
|----------------|----------------------------------------------------------|
| `basic.load`   | directories and paths: mkdir, cd, pwd, ls, rmdir, errors |
| `files.load`   | incp, cat, info, cp, mv, ls, outcp, rm, errors           |
| `defrag.load`  | a fragmented file (clusters 1,2,4) moved to 5,6,7        |
| `nospace.load` | NO CONTIGUOUS SPACE on a full 100 KB disk, then success  |
| `all.load`     | the first three through nested `load`                    |

Every script starts with `format`, so each one can run on its own.

| Data file   | Size     | Clusters |
|-------------|----------|----------|
| `hello.txt` | 31 B     | 1        |
| `notes.txt` | 5,510 B  | 2        |
| `big.txt`   | 10,150 B | 3        |

`outcp` writes `copy.out` (files.load) and `big.out` (defrag.load); compare
them with the originals on the host, e.g. `cmp big.txt big.out`. The disk
file and `*.out` files are ignored by git.
