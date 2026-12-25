# Publishing

The dashboard's Publish page sends one finished video to YouTube, Instagram and TikTok. Nothing is sent until someone presses Publish. The code is in `dashboard/Publishing`, its tests in `tests/dashboard`.

What the sites allow was read from their own documentation on 25 December 2026. Sites change such rules often, so check again when something is refused.

| | YouTube | Instagram | TikTok |
|---|---|---|---|
| Interface | [Data API, resumable upload](https://developers.google.com/youtube/data/guides/using_resumable_upload_protocol) | [Instagram API with Facebook Login](https://developers.facebook.com/documentation/instagram-platform/content-publishing) | [Content Posting API, upload to the inbox](https://developers.tiktok.com/docs/en/content-posting-api-reference-upload-video) |
| Result | Online with the chosen visibility | Online as a Reel, also in the feed | A draft that the person posts from the TikTok app |
| Needs | A Google Cloud project in Personal mode | A Business or Creator account linked to a Facebook Page, and a Meta app | A TikTok app with a sandbox that has the account as a target user |
| Limit | 100 uploads a day | 100 posts in 24 hours | 5 waiting drafts in 24 hours |

Two choices follow from the rules:

- **Instagram uses Facebook Login.** The simpler Instagram Login takes only videos that are already on a public web server.
- **TikTok gets a draft.** Direct posts of an app that TikTok has not audited stay private, and its guidelines exclude apps for one's own account.

## Keys

People sign in on the site's own page. The app secrets and access keys are encrypted by Windows for the current user, in `settings/publishing/keys`. No page, log or file in the repository contains them. On other systems, connecting is refused.

## When something goes wrong

Every site has its own result and is tried again alone. A site's upload is never started a second time by itself once the video may be online:

- YouTube is asked how much it has, and the upload goes on from there.
- Instagram is asked whether the Reel is published.
- TikTok is asked for the status of the upload.

If the site cannot say, the page shows "Not confirmed" and the person decides. After a restart, unfinished uploads wait for "Continue".

## Not tested yet

The tests use stand-ins on the same computer that follow the sites' documentation. Nothing has been sent to the real sites. Open questions until then: whether Meta accepts a sign-in address that starts with `http://localhost` (the setup has another way if not), and whether TikTok lets a draft from a sandbox app be posted publicly.
