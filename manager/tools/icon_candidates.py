# icon_candidates.py <name> <seed> <prompt...> : one 1024 x 1024 picture from a local ComfyUI (127.0.0.1:8188)
# with Z-Image Turbo, saved as icons/<name>.png beside this script's folder of use (the current directory's "icons").
# The icon in use came from: name a1, seed 11, the prompt in manager/Resources/icon/PROMPT.txt (log 1288).
import json, sys, time, urllib.request, urllib.parse, os
HOST = "http://127.0.0.1:8188"
name, seed, prompt = sys.argv[1], int(sys.argv[2]), " ".join(sys.argv[3:])
os.makedirs("icons", exist_ok=True)
out = os.path.join("icons", name + ".png")
graph = {
 "1": {"class_type": "UNETLoader", "inputs": {"unet_name": "z_image_turbo_bf16.safetensors", "weight_dtype": "default"}},
 "2": {"class_type": "CLIPLoader", "inputs": {"clip_name": "qwen_3_4b.safetensors", "type": "lumina2", "device": "default"}},
 "3": {"class_type": "VAELoader", "inputs": {"vae_name": "ae.safetensors"}},
 "4": {"class_type": "ModelSamplingAuraFlow", "inputs": {"model": ["1", 0], "shift": 3}},
 "5": {"class_type": "CLIPTextEncode", "inputs": {"clip": ["2", 0], "text": prompt}},
 "6": {"class_type": "ConditioningZeroOut", "inputs": {"conditioning": ["5", 0]}},
 "7": {"class_type": "EmptySD3LatentImage", "inputs": {"width": 1024, "height": 1024, "batch_size": 1}},
 "8": {"class_type": "KSampler", "inputs": {"model": ["4", 0], "positive": ["5", 0], "negative": ["6", 0], "latent_image": ["7", 0],
        "seed": seed, "steps": 9, "cfg": 1.0, "sampler_name": "res_multistep", "scheduler": "simple", "denoise": 1.0}},
 "9": {"class_type": "VAEDecode", "inputs": {"samples": ["8", 0], "vae": ["3", 0]}},
 "10": {"class_type": "SaveImage", "inputs": {"images": ["9", 0], "filename_prefix": "t4p_icon_" + name}},
}
req = urllib.request.Request(HOST + "/prompt", data=json.dumps({"prompt": graph}).encode(), headers={"Content-Type": "application/json"})
try:
    pid = json.load(urllib.request.urlopen(req))["prompt_id"]
except urllib.error.HTTPError as e:
    print("refused:", e.read().decode()[:600]); sys.exit(1)
for _ in range(600):
    time.sleep(1)
    hist = json.load(urllib.request.urlopen(HOST + "/history/" + pid))
    if pid in hist:
        status = hist[pid].get("status", {})
        outputs = hist[pid].get("outputs", {})
        if "10" in outputs:
            img = outputs["10"]["images"][0]
            data = urllib.request.urlopen(HOST + "/view?" + urllib.parse.urlencode(img)).read()
            open(out, "wb").write(data); print("made", out); sys.exit(0)
        if status.get("status_str") == "error":
            print("error:", json.dumps(status)[:600]); sys.exit(1)
print("timeout"); sys.exit(1)
