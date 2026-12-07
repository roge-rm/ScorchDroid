#!/usr/bin/env python3
"""Sends one ntfy alert to Dan: notify.py MESSAGE.

Same as notify-dan, but with a token file the directory's own user can read,
so the shared /etc/notify-dan/token can stay root only.
"""
import os
import sys
import urllib.request

URL = os.environ.get("SCORCHDROID_NOTIFY_URL", "https://ntfy.hunke.ws/alerts")
TOKEN_FILE = os.environ.get("SCORCHDROID_NOTIFY_TOKEN_FILE", "/etc/scorchdroid/ntfy-token")


def main():
    if len(sys.argv) != 2:
        print("usage: notify.py MESSAGE", file=sys.stderr)
        return 2
    message = sys.argv[1]
    print(message, file=sys.stderr)
    try:
        with open(TOKEN_FILE) as f:
            token = f.read().strip()
        request = urllib.request.Request(URL, data=message.encode(), method="POST")
        request.add_header("Authorization", f"Bearer {token}")
        request.add_header("Title", "ScorchDroid server list")
        with urllib.request.urlopen(request, timeout=10) as reply:
            return 0 if reply.status == 200 else 1
    except Exception as error:
        print(f"notify.py: could not send: {error}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
