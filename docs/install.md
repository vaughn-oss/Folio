---
title: Install from the disc
---

Install from the disc

Folio has been used only in a virtual machine. It is still under heavy development. Use it at your own risk.

Booting this disc, and installing it onto another disk, have not been carried through. The steps below are what the installer is written to do. Erase and install deletes every file on the disk you choose.

## Get the disc

The disc is not in this repository. Do not add `folio.iso` here, and do not attach it to a GitHub release. The image has not had a security review.

Someone who pressed a disc gives you a folder. The folder holds three files: `folio.iso` (about 12 GB), `SHA256SUMS`, and a short card. Copy that folder onto the machine where you will try it. In the folder, run:

```
sha256sum -c SHA256SUMS
```

It must print `folio.iso: OK` before you boot it.

1. Create a virtual machine with UEFI firmware. Turn Secure Boot off. Legacy BIOS will not start this disc.
2. Attach `folio.iso` as the optical disc.
3. Add an empty second disk, larger than the disc. The installer needs room for the system, a 512 MiB boot area, and 2 GiB of swap.
4. Boot. The desktop opens as live. The password is folio.

The rest of this page is what to do after the desktop is open.

 What you are booting

The public disc is UEFI only. Its volume name is `FOLIOISO`. The boot menu entry is **Folio**.

The disc signs in by itself as **live**. The published password is **folio**. Root has no password on the public disc. The account from the machine that pressed the disc is not on it.

Firmware Secure Boot has to be off. The EFI boot file is not signed for firmware keys.

The public disc leaves out personal home directories, the build sources, the package caches, and the password of the machine that pressed it. A disc is a snapshot. Changes made on the manuscript after the press are not on that disc.

While the disc is running, treat it as a place to look and to press from. If the live system cannot keep writes, the disc itself stays unchanged. A copy that keeps your work is a disk you install onto.

The file you checked is a snapshot. Changes made after it was pressed are not on it.

The development machine used 8 GB of RAM and several processors. Xfce is the desk. This virtual machine is the only setting Folio has been used in.

## Install onto the empty disk

Open the book. From a terminal that is `folio book`. From the menu it is the Folio application.

Choose **Press a disk**.

**Format this disk for me** is already on. Leave it on. The button reads **Erase and install**.

Pick the empty disk. The disk this system is running from is listed and refused. A live disc is not that disk, so the empty disk can be chosen. If the only disk is the one Folio is running from, the button stays grey. Attach another disk and open the list again.

Fill in **Account on this computer**. Type a username, then the password twice. That account is created on the new disk. The live account, and any account from the machine that pressed the disc, are not kept. The password for this account is not the password that authorizes the press, and it is not written into the ledger.

Read the confirmation. It names the disk and the layout:

- a boot area, so the computer can start
- swap
- the rest of the disk for Folio

**Erase and install** deletes that disk. **Go back** leaves it alone.

The press then asks for the password that authorizes the press. On the public disc that password is `folio`. It authorizes the press once. It is not the password of the new account, and it is not written into the ledger.

When the press finishes, the empty disk holds:

| Part | Size | Label | Use |
| --- | --- | --- | --- |
| First | 512 MiB | FOLIOEFI | EFI boot area |
| Second | 2 GiB | FOLIOSWAP | swap |
| The rest | whatever remains | FOLIO | the system |

The installed disk has the account you typed. The greeter asks for it. Xfce is the desk. The public disc did not carry personal homes, the build sources, or the package caches, so those are not on the installed disk either. Shut down, detach the disc, and boot the new disk with UEFI. Secure Boot stays off.

## If you turn formatting off

Turn **Format this disk for me** off only when you mean to type the device name yourself. The button changes to **Press**. You must type the device name exactly, such as `/dev/sdb`. A mismatch stops the press. The running disk is still refused.

## What not to do

Do not choose a disk that has files you need. The press formats the whole disk.

Do not expect the disc you booted to become the installed system. Folio will not press the disk it is running from.

Do not treat a successful look around the live desktop as a finished install. That path has not been completed, even in the virtual machine.
