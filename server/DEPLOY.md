# Deploying Golf It to Cloud Run

You run every step here yourself. Run the commands in a terminal from the top of the repo (the `Golf_It` folder with the `Dockerfile`), not from `server/`: the image compiles the game from `src/` as well.

Project: `csci565-510802` · Region: `us-west1` · Image: `us-west1-docker.pkg.dev/csci565-510802/golf-it/golf-it:latest`

## 1. Once: sign in and set up the project

Sign in (opens your browser):

```bash
gcloud auth login
```

Turn on Cloud Run and Artifact Registry. This does nothing if they're already on.

```bash
gcloud services enable run.googleapis.com artifactregistry.googleapis.com --project csci565-510802
```

Make a folder in Google's registry for the image. Artifact Registry replaced the old Container Registry (gcr.io). If it says the repository already exists, that's fine.

```bash
gcloud artifacts repositories create golf-it --repository-format=docker --location=us-west1 --project csci565-510802
```

Let Docker push there. Your Docker is already set up for us-west1, so this only confirms it.

```bash
gcloud auth configure-docker us-west1-docker.pkg.dev
```

## 2. Every time: build and push the image

This one build compiles the game for the browser (with Emscripten) and packs it into the website. The first time, it downloads Emscripten's image (about 0.8 GB). `--platform linux/amd64` matters: Cloud Run only runs Intel/AMD images, and a Mac builds ARM images by default.

```bash
docker build --platform linux/amd64 -t us-west1-docker.pkg.dev/csci565-510802/golf-it/golf-it:latest .
```

```bash
docker push us-west1-docker.pkg.dev/csci565-510802/golf-it/golf-it:latest
```

## 3. Deploy: pick one

### A. In the Cloud Run console

1. Open <https://console.cloud.google.com/run?project=csci565-510802> and click **Deploy container** (or **Create service**).
2. **Container image URL**: click **Select**, then Artifact Registry → `golf-it` → `golf-it` → `latest`.
3. **Service name** `golf-it`, **Region** `us-west1`.
4. **Authentication**: allow public access (unauthenticated), so anyone with the link can open it.
5. **Scaling**: minimum instances **1**, maximum instances **1**.
6. Under **Containers → Settings**: container port **8080**, request timeout **3600** seconds. The timeout is how long a WebSocket can stay connected.
7. Under **Variables & secrets**, add `DJANGO_SECRET_KEY` set to a long random string. Make one with:
   ```bash
   python3 -c "import secrets; print(secrets.token_urlsafe(50))"
   ```
8. Click **Create**. When it finishes, the URL is at the top of the service's page.

Google moves console labels around now and then, so the names may be slightly different.

### B. The same thing as one command

```bash
gcloud run deploy golf-it \
  --image us-west1-docker.pkg.dev/csci565-510802/golf-it/golf-it:latest \
  --region us-west1 --project csci565-510802 \
  --port 8080 \
  --min-instances 1 --max-instances 1 \
  --timeout 3600 \
  --allow-unauthenticated \
  --set-env-vars DJANGO_SECRET_KEY="$(python3 -c 'import secrets; print(secrets.token_urlsafe(50))')"
```

It prints the service URL at the end.

## 4. Check it

Open the URL. You should see the game, and under it the line `WebSocket: working (server replied "hello")`, which shows WebSockets make it through Cloud Run.

To try the exact same image on your own computer first:

```bash
docker run --rm -p 8080:8080 -e DJANGO_SECRET_KEY=local-test us-west1-docker.pkg.dev/csci565-510802/golf-it/golf-it:latest
```

Then open <http://localhost:8080>.

## Updating it later

1. Build and push again (step 2).
2. Deploy the new image:
   - **Console:** on the service page click **Edit & deploy new revision**, pick the new image, then **Deploy**.
   - **Command line:**
     ```bash
     gcloud run deploy golf-it --image us-west1-docker.pkg.dev/csci565-510802/golf-it/golf-it:latest --region us-west1 --project csci565-510802
     ```

     It keeps the other settings and the secret key.

## Things to know

- **Cost:** with minimum instances at 1, one copy runs all the time and is billed even with no visitors. When grading is done, delete it:
  ```bash
  gcloud run services delete golf-it --region us-west1 --project csci565-510802
  ```
- **The sqlite database lives inside the container.** It starts empty on every deploy or restart, so nothing saved there is permanent.
- **"Setting IAM policy failed" when allowing public access** means the school's Google organization blocks public services. Ask your instructor how they want it handled. The service still deploys, but only signed-in project members can open it.
- **"Container manifest type ... must support amd64/linux"** means the image was built without `--platform linux/amd64`. Build again with it.
