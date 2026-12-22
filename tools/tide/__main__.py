import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))


def main():
    if len(sys.argv) > 1:
        from tide.command import run
        return run(sys.argv[1:])
    from tide.screens import Tide
    return Tide().run()


if __name__ == "__main__":
    sys.exit(main())
