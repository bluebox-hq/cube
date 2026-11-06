"""Test coupon for the round press-in USB-C socket: three hole sizes in a 2.4 wall (the cube's) and a
1.2 wall. Print it in a few minutes, press the socket in, put the best size into concept.py (SOCK_D)."""
import os

import concept as c

HOLES = (12.0, 12.2, 12.4)


def main():
    plate = c.box(0, 66, 0, 40, 0, 2.4) - c.box(-1, 67, 20, 41, 1.2, 3)   # back row thinned to 1.2
    for i, d in enumerate(HOLES):
        for y in (10, 30):
            plate = plate - c.cyl_z(d, -1, 4, 11 + i * 22, y)
    # size marks: 1, 2, 3 notches on the front edge
    for i in range(len(HOLES)):
        for k in range(i + 1):
            plate = plate - c.box(11 + i * 22 - 3 + k * 2.5, 11 + i * 22 - 2 + k * 2.5, -1, 1.2, -1, 4)
    path = os.path.join(os.path.dirname(os.path.abspath(__file__)), "socket-test.stl")
    c.ex.write_ascii_stl(path, c.ex.to_trimesh(plate), "socket_test")
    print(path)


if __name__ == "__main__":
    main()
