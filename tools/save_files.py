import argparse
from pathlib import Path

SAVE_FILES = (
    ("manifest.bin", 8192),
    ("settings.bin", 2048),
    ("resume.bin", 512),
    ("queue.bin", 1024),
)


def prepare_file(path, size):
    data = path.read_bytes() if path.is_file() else b""
    if len(data) < size:
        path.write_bytes(data + bytes(size - len(data)))


def prepare(rippl_directory):
    rippl_directory.mkdir(parents=True, exist_ok=True)
    for name, size in SAVE_FILES:
        prepare_file(rippl_directory / name, size)


def main():
    parser = argparse.ArgumentParser(
        description="Create the fixed-size files the player overwrites to save its state"
    )
    parser.add_argument("--rippl", type=Path, required=True, help="the card's /.rippl folder")
    arguments = parser.parse_args()
    prepare(arguments.rippl)


if __name__ == "__main__":
    main()
