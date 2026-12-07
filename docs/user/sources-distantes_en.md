# Open photos from a remote source

*[Français](sources-distantes.md) | [English](sources-distantes_en.md)*

1. Open your profile on the website, then choose **Applications**. Create a
   read token and copy the server address.
2. In IPR, open **File → Remote Sources**. Enter the HTTPS address and token,
   then choose **Connect**. The drive-photo server is offered by default.
3. Choose an account and folder. IPR shows the thumbnails in the filmstrip.
   Click a photo to download and open the original. Choose **Cancel Download**
   to stop the transfer.
4. When the server is unreachable, select an account and a folder you previously
   browsed. You can open originals that are still cached.

Under **Preferences → Interface**, adjust the remote cache limit. IPR evicts the
least recently used images to free space. Edits stay on your computer in the
`.ipr` sidecar and its `.ipr-data` assets. IPR finds the sidecar again after
downloading the original a second time.

Use **Remove Account** in IPR to remove an account. To invalidate its token,
revoke it under **Applications** on the website. If access has expired, create
another token and connect the same account to replace it.
