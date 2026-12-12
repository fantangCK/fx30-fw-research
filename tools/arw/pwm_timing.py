"""Convert PWM stripe measurements in a Sony FX30 Bayer image to row timing."""

import argparse
import math


FX30_MODES = {"0xA000": 1040 / 72, "0xA100": 440 / 72}


def positive_float(value):
    number = float(value)
    if not math.isfinite(number) or number <= 0:
        raise argparse.ArgumentTypeError("expected a finite positive number")
    return number


def nonnegative_float(value):
    number = float(value)
    if not math.isfinite(number) or number < 0:
        raise argparse.ArgumentTypeError("expected a finite nonnegative number")
    return number


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--hz", type=positive_float, required=True, help="PWM frequency in Hz")
    parser.add_argument("--height", type=int, default=4168, help="Bayer image height in rows (default: 4168)")
    measurement = parser.add_mutually_exclusive_group(required=True)
    measurement.add_argument("--spacing", type=positive_float, help="average spacing in original image rows")
    measurement.add_argument("--count", type=int, help="number of same-phase stripes, including both endpoints")
    parser.add_argument("--first-row", type=nonnegative_float, help="center of first dark stripe, zero-based")
    parser.add_argument("--last-row", type=nonnegative_float, help="center of last dark stripe, zero-based")
    args = parser.parse_args()

    if args.height < 2:
        parser.error("--height must be at least 2")
    if args.count is not None and args.count < 2:
        parser.error("--count must be at least 2")
    has_endpoints = args.first_row is not None or args.last_row is not None
    image_span = args.height - 1
    range_us = None
    if has_endpoints:
        if args.count is None or args.first_row is None or args.last_row is None:
            parser.error("--first-row and --last-row require each other and --count")
        if not 0 <= args.first_row < args.last_row <= image_span:
            parser.error("expected 0 <= first row < last row <= height - 1")
        spacing = (args.last_row - args.first_row) / (args.count - 1)
        method = f"首末暗纹中心，{args.count - 1} 个周期"
    elif args.spacing is not None:
        spacing = args.spacing
        method = "输入平均暗纹间距"
    else:
        spacing = image_span / args.count
        method = "全图暗纹数粗估，假定暗纹覆盖全高，且每个周期都数到了"
        range_us = tuple(
            1e6 / args.hz * intervals / image_span
            for intervals in (args.count - 1, args.count + 1)
        )

    line_us = 1e6 / args.hz / spacing
    print(f"输入光源频率 {args.hz:g} Hz，{method}")
    print(f"暗纹间距 {spacing:.2f} 行，行周期 {line_us:.3f} µs")
    print(f"有效图像首末行扫描时间 {line_us * image_span / 1000:.3f} ms")
    if range_us is not None:
        print(f"计入首尾不完整周期，行周期约 {range_us[0]:.3f}–{range_us[1]:.3f} µs")
    for mode, nominal_us in FX30_MODES.items():
        expected_spacing = 1e6 / args.hz / nominal_us
        difference = (line_us / nominal_us - 1) * 100
        print(
            f"{mode} 标称 {nominal_us:.3f} µs，预期间距 {expected_spacing:.2f} 行，"
            f"测量行周期相对标称 {difference:+.1f}%"
        )
    print("换算依赖光源实际频率和原始图像行坐标。行周期只用于时序对照。")


if __name__ == "__main__":
    main()
