import pathlib
import time
import winsound

WAV = str(pathlib.Path(__file__).with_name("ft8_test_15s.wav"))
print("Expect these six messages in every slot:\n"
      "  CQ G0ABC IO91\n  CQ K1ABC FN42\n  K1ABC W9XYZ EN37\n"
      "  W9XYZ K1ABC -11\n  K1ABC W9XYZ R-09\n  CQ PJ4/K1ABC\n")
for n in range(8):
    time.sleep(15 - time.time() % 15)
    print(time.strftime("%H:%M:%S UTC", time.gmtime()), f"playing {n + 1} of 8", flush=True)
    winsound.PlaySound(WAV, winsound.SND_FILENAME | winsound.SND_ASYNC)
time.sleep(15)
