# Maintenance scripts

| File | What |
|---|---|
| `sync_from_workdir.py` | copies finished work from a commit of the working project, with a leak check; see [docs/publishing.md](../docs/publishing.md) |
| `sync_map.csv` | what is copied (patterns of the working project's paths) |
| `sync_profile.txt` | which working-project revision feeds the checked-out branch |
| `sync_allow.txt` | accepted findings of the leak check |
| `synced_files.txt`, `last_sync.txt` | written by the script: the synced files and the revision |
