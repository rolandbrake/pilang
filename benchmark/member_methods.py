# Repeated calls to different methods on the same instance.
import time


class Worker:
    def first(self, value):
        return value + 1

    def second(self, value):
        return value + 1

    def third(self, value):
        return value + 1

    def fourth(self, value):
        return value + 1


def main():
    worker = Worker()
    value = 0
    i = 0
    t0 = time.perf_counter()
    while i < 250_000:
        value = worker.first(value)
        value = worker.second(value)
        value = worker.third(value)
        value = worker.fourth(value)
        i += 1
    print((time.perf_counter() - t0) * 1000)
    assert value == 1_000_000, "incorrect method result"


main()
