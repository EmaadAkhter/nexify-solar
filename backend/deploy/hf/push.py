"""Build the release binary first (cargo build --release -p api), then:

    HF_TOKEN=... python3 deploy/hf/push.py OWNER/SPACE

Uploads the Dockerfile, README, start script, migrations and the compiled
program to a Hugging Face Docker Space. Secrets are set in the Space settings
(or with --secrets KEY=VALUE ...), never uploaded as files.
"""
import os, shutil, sys, tempfile
from huggingface_hub import HfApi

here = os.path.dirname(os.path.abspath(__file__))
backend = os.path.dirname(os.path.dirname(here))
repo = sys.argv[1]
api = HfApi(token=os.environ["HF_TOKEN"])
api.create_repo(repo, repo_type="space", space_sdk="docker", exist_ok=True)
with tempfile.TemporaryDirectory() as d:
    for f in ("Dockerfile", "README.md"):
        shutil.copy(os.path.join(here, f), d)
    shutil.copy(os.path.join(backend, "deploy", "fly-start.sh"), d)
    shutil.copy(os.path.join(backend, "target", "release", "api"), os.path.join(d, "nexify-api"))
    shutil.copytree(os.path.join(backend, "migrations"), os.path.join(d, "migrations"))
    api.upload_folder(repo_id=repo, repo_type="space", folder_path=d, commit_message="Deploy Nexify API")
print(f"https://huggingface.co/spaces/{repo}")
