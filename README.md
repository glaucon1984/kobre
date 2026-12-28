> [!NOTE]
> **Kobre is a fork of [Kobalt by Nico Verbruggen](https://github.com/nicoverbruggen/kobalt).** This branch is Kobalt for Kobo devices with Lua plugins added, among them X-Ray. Everything else is Nico Verbruggen's work and is documented below as he wrote it: where the text says Kobalt, the packages of this fork show Kobre.
>
> **Renamed in December 2026.** Until then this fork was published as Kobalt, at `glaucon1984/kobalt`. Nico Verbruggen reserves the name Kobalt for the original project and asks forks to take another, so the app and this repository are called Kobre from the releases `kobo-v1.0-RC.1-plugins.1` and `pocketbook-v0.15.0` on. Earlier releases keep the old name in their titles and notes. Links to the old address are redirected here. A reader installed from this fork under the old name is offered Kobre as an ordinary update from inside the reader (on Kobo devices with the update channel set to Nightly), and nothing moves on the device: its folders, settings and reading data keep their places and their names.
>
> The name is the Spanish *cobre*, copper: the element beside nickel and cobalt, spelled with a K for Kobo.
>
> Kobre is an independent project. It is not affiliated with, or endorsed by, Rakuten Kobo.

# Kobre

Kobre is Kobalt with two additions:

- **A version for PocketBook e-readers.** [Kobre on PocketBook](https://github.com/glaucon1984/kobre/blob/pocketbook/doc/pocketbook.md) covers installing, using and updating it.
- **Lua plugins on PocketBook and Kobo devices**, among them X-Ray: cards about a book's characters and terms that show only what you have read so far. See [Plugins](doc/plugins.md).

Packages are on the [releases page](https://github.com/glaucon1984/kobre/releases): `pocketbook-v…` for PocketBook e-readers and `kobo-v…` for Kobo devices. Each release's notes say how to install it, and both versions update themselves from inside the reader afterwards.

Please report problems with Kobre here, not to the original project.

---

## The original project's README

Everything below is the README of Kobalt by Nico Verbruggen, kept as he wrote it so that his changes to it keep arriving here. It describes the original project, which is why it says Kobalt and shows Kobalt's logo. This branch, `kobo-develop`, holds the version for Kobo devices; the PocketBook version is on the `pocketbook` branch.

<p align="center">
  <img src="assets/kobalt.svg" alt="Kobalt" width="320" height="208">
</p>

**Kobalt is an EPUB reader with a Qt reading interface. Its rendering engine is [Blaze](doc/engines.md), Kobalt’s fork of CREngine, which is optimized for low-power, single core ARM chips.**

The reader UI is its own thing, and it comes with a library organization option for platforms where integration with existing library features isn't possible. On Android, for example, it runs as a standalone app, and on Kobo and PocketBook it runs somewhat integrated into the original OS.

### Which platforms are currently supported?

- **Kobo** (the primary platform; Kobo OS 4.x and Kobo OS 6.x beta)

### Which platforms are currently experimental?

- **Android** (universal ARM, Android 9+)
- **PocketBook** (universal ARM, 6.10+)
- **Kindle** (jailbroken devices only, 5.12+)

Firmware compatibility varies by model. See the [device support list](doc/device-support.md) and [Kindle firmware table](doc/kindle-compatibility.md).

### Which platforms are for development only?

- **macOS** (ARM)
- **Linux** (AMD64)

### Desktop development

Follow the [macOS setup guide](doc/building.md#mac) or the [Linux setup guide](doc/building.md#linux). Once the prerequisites are installed, run `./start.sh` from the repository root and choose **Build and launch desktop**. The build guide also covers building and running tests from the terminal.

## Installing and removing Kobalt

The easiest way to install Kobalt is via [the website](https://kobalt.nicoverbruggen.be). For manual installation, follow the instructions for [Kobo](doc/installation.md#manual-installation), [Android](doc/installation.md#install-on-android), [PocketBook](doc/installation.md#install-on-pocketbook) or [Kindle](doc/kindle-install.md).

> [!TIP]
> On Kobo, Android, PocketBook and Kindle, open **Settings → About → Manage updates...** to check for updates. If your build doesn't show this option, download the latest version from the website.

## Issues and contributions

This repository contains Kobalt's public source. Please use the [Discussions](https://github.com/nicoverbruggen/kobalt/discussions) tab here on GitHub to report bugs, share ideas, or ask questions. GitHub Issues are not used, and planned or in-progress work is tracked separately on the [public tracker](https://kobalt-dev.nicoverbruggen.be/tracker).

If you have a sample book that exhibits an issue, please attach it if you are permitted to do so. This helps reproduce and fix issues more quickly. You may want to consider scrambling a book's text and having its images blacked out with my [scrambler](https://kobalt-dev.nicoverbruggen.be/scramble) or a similar plugin for Calibre to avoid sharing copyrighted content. Thank you!

### Pull request policy

I do not accept pull requests on this repository, and unsolicited PRs will be closed. If you have a bug fix or feature idea, please open a thread in [Discussions](https://github.com/nicoverbruggen/kobalt/discussions) instead, or feel free to maintain your own fork (see [Publishing a fork](#publishing-a-fork) below).

## Publishing a fork

The name *Kobalt* is reserved for the original project. To avoid confusion, I ask you to give your app a different name before publishing a direct fork or another EPUB reader based on this project. If you are releasing a fork, please identify your app as a fork of Kobalt on its about screen and at the top of its README.

Include a link to [the original Kobalt repository](https://github.com/nicoverbruggen/kobalt) in the README notice, too. This way people can find their way back to the original.

## Acknowledgements

For a complete list, please check out [the acknowledgements](doc/acknowledgements.md) document.

### KOReader

[KOReader](https://koreader.rocks/) is an amazing piece of software, and some of its source is used (the renderer, for example) to make this project possible. A big thanks to the contributors of KOReader. If you feel like Kobalt is too limited in its features, you probably want to be using that instead of this.

## Disclaimers

1. This project is not affiliated with Rakuten Kobo Inc., the tolino alliance, PocketBook International SA, Amazon, or Google LLC. Kobo, tolino, PocketBook, Kindle and Android are trademarks of their respective owners.
2. The creator of Kobalt does not encourage or endorse the removal of DRM, and Kobalt does not allow for it. Kobalt only opens DRM-free books. Support your favorite author by purchasing their books.
3. This project was made with the help of agentic engineering with models from OpenAI and Anthropic. I would not have been able to make this project otherwise. Instructions intended for agents are included in [AGENTS.md](AGENTS.md).

## License

Like KOReader, this project is available under an open source license. Kobalt's own source code uses the MIT license in [LICENSE](LICENSE). Blaze and its changes to CREngine use GNU GPL v2 or later, and Qt patches use Qt's licenses. Third-party code and assets retain their own licenses and notices.

The combined package includes GPL and AGPL code and is distributed under GNU AGPL v3, without warranty. Binary releases include the corresponding source and dependency sources.
