# Field access at one instruction site across two classes.
import time


class First:
    def __init__(self):
        self.value = 1


class Second:
    def __init__(self):
        self.value = 2


def read_value(obj):
    return obj.value


def main():
    first = First()
    second = Second()
    total = 0
    i = 0
    t0 = time.perf_counter()
    while i < 500_000:
        total += read_value(first)
        total += read_value(second)
        i += 1
    print((time.perf_counter() - t0) * 1000)
    assert total == 1_500_000, "incorrect field result"


main()
