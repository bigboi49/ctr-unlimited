# Host a Pack Garage library on Google Drive

Friends can paste a link into **Browse Packs.exe** starting with CTR Funlimited 0.1.3. The first download is a small catalogue containing previews, pack details and Drive file IDs. Installation downloads one ZIP per chosen track and one ZIP per chosen racer at the requested quality. A full roster remains optional.

## Prepare a shareable folder

Use a dedicated Google account if you want to keep your personal details separate. Google says people who receive a link can see the [file owner's name and email](https://support.google.com/a/users/answer/9283053?hl=en_gh). A link can be forwarded. Everyone with access to the folder can browse its contents in Drive, including files outside the catalogue. Put only material you have permission to distribute in this folder.

Start from a staged library. If a maintainer supplied one, check that it contains `pack-index.zip` at the top level, then skip to the upload step. If you have a [grouped library](PACKS.md) with `catalog.json`, create a review sheet and stage the approved entries in a fresh directory. Keep the sheet outside the published folder.

```powershell
python -B tools/pack-garage/stage_library.py local-packs --review-sheet review.csv
# Mark cleared entries APPROVED in Redistribution, add a Review note and keep the source credit.
# Then create the separate folder.
python -B tools/pack-garage/stage_library.py local-packs --approved-sheet review.csv --tag packs-1 --output drive-library
```

Check the staged directory with **Open pack folder** in Pack Garage. Leave the ZIPs closed. Keep any `low` and `medium` subfolders in place. A staged library contains individual ZIPs, so friends can download one racer from a large group. A folder of ordinary pack ZIPs on its own lacks the required catalogue.

## Upload and create the link

1. Open [Google Drive](https://drive.google.com/drive/my-drive). Use **New → Folder upload** to [upload the entire staged folder](https://support.google.com/drive/answer/2424368?hl=en). Wait for the upload to finish. Keep the game, BIN, credentials, settings, saves and review sheet outside it.
2. In **My Drive**, select that folder and set **Share → General access → Anyone with the link → Viewer**. Allow viewers to download files. Copy the folder link. [Drive sharing settings](https://support.google.com/drive/answer/2494822?hl=en) may be restricted by an organisation.
3. Create a new project at [Google Apps Script](https://script.google.com/). Copy the entire [MakeDriveLink.gs](../tools/pack-garage/MakeDriveLink.gs) into the editor in place of the starter function. Replace `PASTE_GOOGLE_DRIVE_FOLDER_LINK_HERE` with the copied link, keeping the quotes.
4. Next to **Services**, click **+**, choose **Drive API**, select **v3** and leave its identifier as **Drive**. Click **Add**. Apps Script's [default project enables the API](https://developers.google.com/apps-script/guides/services/advanced) when you add the service.
5. Save and run **makeGarageLink**. Review the Google permissions for your own script. Only the library owner does this. The script uses Drive access to list this folder and its quality subfolders, read the preview index and create or refresh its own `pack-garage.zip`. It never changes sharing permissions. No deployment, separate API key or running server is needed.
6. Copy the **whole link** printed in the execution log, including the `#garage=` suffix. Try it in Pack Garage on a separate Windows installation and download one racer and one track. Share the link separately from the game. Keep your script project private.

## Which link should I send?

- The generated folder link checks the catalogue's SHA-256. It opens the shared folder in a browser. In Pack Garage it opens the catalogue that was current when the link was made.
- For a link that follows future updates, use Drive's **Copy link** directly on **pack-garage.zip**. This also works if a chat service strips the end of the generated link. This link trusts the current version in Drive.
- A plain Drive folder link omits the catalogue file ID. The app needs one of the two links above. Friends never need to paste a Google password, API key or sign-in code.

The checksums protect against incomplete or changed files. They cannot verify the identity of whoever shared the link. Use a trusted source. Pack Garage refreshes a saved or bundled catalogue on startup. Press **Ctrl+L** to stop automatic loading or change the link. The game and local ZIP browser work offline.

## Updates and troubleshooting

When adding or replacing content, finish the upload before rerunning the same script project. Replace existing files in Drive or use a fresh folder for a new snapshot. Two different files with the same name will block indexing. A new snapshot in a fresh folder keeps the old one working. The script updates only a catalogue it previously created. Rerunning it can change the digest, so send the new generated link or use the stable file link.

If browsing fails, check the **pack-garage.zip** download in a signed-out browser. If a single selection fails, check the specific pack and its quality folder. Google can limit a busy file, require a sign-in or show a warning page. Pack Garage rejects those responses. Wait until the file is available or use **Open pack folder** with trusted local ZIPs. Completed installations are kept. **Hide installed** helps when retrying a selection.
