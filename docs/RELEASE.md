# Windows portable releases

Use the connected Google Drive plugin to keep five verified Windows portables in **My Drive**. Deliver only the tested `GHOVLZ-<version>-Windows-x64.zip`. Keep the archive private. Leave other products, shared files, audio and demo projects alone.

1. After a successful build, test the extracted ZIP. List My Drive with `list_folder(url="root")` and verify the listing covers all matching releases. Increase the listing limit if needed. For each matching root ZIP, read `get_file_metadata` with fields `id,name,mimeType,modifiedTime,parents,shared,driveId,sha256Checksum,size,webViewLink`.
2. Save a temporary UTF-8 JSON inventory outside the repo. Set `root_id` to the verified root folder ID and `files` to an array of the connector's normalized metadata objects. Keep `id`, `title`, `mime_type`, `parent_ids`, `shared`, `modified_time` and `sha256_checksum` intact. Use an empty array only for a verified first release.
3. Run the local planner from the repo root. It checks both portable executables and ZIP integrity, hashes the file and prints one proposed action. It has no network access or credentials.

   ```powershell
   python tools/plan_drive_release.py "PATH_TO_ZIP" "PATH_TO_INVENTORY_JSON"
   ```

4. For `skip`, the same bytes already exist. For `upload_file`, use the printed `args` to create a private ZIP at root. At five builds, `update_file` replaces the oldest slot's bytes and name together and preserves its ID. Check that the slot still matches `previous` and remains private at root immediately before writing. Refresh the inventory if it changed. Rotation uses modification time because overwrites preserve creation time. Old links will follow their reused slots.
5. Read back the returned ID and compare its size, SHA-256, name, parent and sharing with the plan. Use the verified Drive URL. If a write times out, refresh the inventory before retrying. On a name collision with different bytes, increment the release version and rebuild.

Run `python -B tools/test_plan_drive_release.py` to exercise rotation locally with synthetic files.

## Optional drum regression check

Set `GHOVLZ_DRUM_EVAL` to a local folder containing matching `<name>_MIX.wav` and `<name>_class.txt` pairs, then run `GhovlzTests.exe "[.score-drums]"`. Label files contain onset seconds and a class code separated by whitespace. The test uses Balanced stem assist, the Halpern drum map, and unquantized timing. It reports matched, predicted and labeled counts for kick (KD), snare (SD), hats (HH), toms (TT) and cymbals (CY). Each event can match once within 50 ms in the same class. OT events are outside these five classes. Pool counts before computing F1 as twice the number of matches divided by the total predictions and labels.

Keep tuning songs and evaluation songs separate. Recheck false hits on songs without toms or cymbals. See [MDB Drums](https://github.com/CarlSouthall/MDBDrums) for annotation format and license. Keep research audio and labels out of the repository and portable.

