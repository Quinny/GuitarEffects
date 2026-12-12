from signal import pause
from gpiozero import Button
import requests

session = requests.Session()


def push_pedal(idx):
    def inner():
        print("Pressed", idx)
        try:
            session.post(f"http://localhost/push_button/{idx}", timeout=1.0)
        except requests.RequestException as err:
            print(f"Failed to push pedal {idx}: {err}")
    return inner


button_map = {
    21: 0,
    20: 1,
    16: 2,
    12: 3,
    6: 4,
}

buttons = []
for gpio_pin, pedal_index in button_map.items():
    button = Button(gpio_pin, pull_up=True, bounce_time=0.002)
    button.when_pressed = push_pedal(pedal_index)
    buttons.append(button)

pause()
