---
title: Folio
---

<p align="center">
  <img src="images/folio-mark.jpg" alt="Folio" width="240">
</p>

 Folio

Folio has been used only in a virtual machine. It is still under heavy development. Use it at your own risk.

Booting the disc, and installing it onto another disk, have not been carried through. Erase and install deletes every file on the disk you choose. Do not point it at a disk that has anything you need.

Folio 13.1 is a manuscript operating system. The machine you are running is the working copy. A bootable disc is pressed from that copy. It is built from Linux From Scratch 13.1-systemd, and then it keeps its own name.



What makes it different

The running system is the manuscript. Folio is not a theme laid over another distribution. An edition is pressed from the machine itself.

A ledger sits at `/var/lib/folio/ledger`. Each recorded change is a numbered page. Pages are added. They are not rewritten. `folio log` adds a page. Installs made through the sealed volume are recorded after they succeed.

New programs are compiled from source onto `/usr` with `folio build`. The archive stays in `/sources`, which a public press leaves out. Flatpak stays for large applications. Programs already installed on the sealed volume `/arch` stay there, and their libraries are not mixed into the manuscript. `/arch/usr/bin` is not placed on the manuscript `PATH`.

The book is the desktop application. It shows the ledger. It can also press the manuscript onto another disk. That press asks for a new account. The account on the machine doing the press is not copied. It will not press the disk it is running from. With Format this disk for me left on, the button reads Erase and install. Folio then creates a boot area, swap, and the system. Turning that off asks you to type the device name, and the name must match.

Xfce is the desk that comes with an install. Another desk is two files: a short description, and an installer. `folio desktop` lists them.

A user session lists Folio and the account. Root keeps the machine name.

The page is paper `#f4efe4`, the type is ink `#1a1612`, and the rule is vermilion `#d1432a`.

The disc is a file named `folio.iso`. It is not in this repository, and it is not a GitHub release. The image has not had a security review. [Install from the disc](install.md) is the short way to check a folder you were given and boot it. A pressed disc is a snapshot of the manuscript at the time it was pressed. It signs in as live. The published password is folio. Firmware Secure Boot has to be off.

## License

The press, the book, these pages, and the Folio look are under the [MIT License](license.md). You may use, copy, modify, and share them. Keep the copyright notice with the copies. There is no warranty.

A pressed disc also contains the kernel and other programs. Those stay under their own licenses. The MIT License does not replace them.
