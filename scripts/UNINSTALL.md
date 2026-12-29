# Uninstalling the Dell C1765 Apple Silicon Debug package

In Terminal, run:

```sh
sudo "/Library/Application Support/Dell C1765 Apple Silicon Debug/uninstall-dell-c1765-test.sh" --yes
```

This removes only the `Dell C1765 - Apple Silicon Debug.app` ICA module, its dedicated support/log directory, and the `com.dell.c1765.applesilicon.debug.ica` receipt. It never changes the official Dell ICA module, printer queues, or unrelated Dell software.
