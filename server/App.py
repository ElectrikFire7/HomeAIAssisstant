from fastapi import FastAPI

from Controller.agent_controller import agent_router
from Controller.health_controller import health_router
from Controller.results_controller import results_router
from Controller.send_controller import send_router
from Controller.task_controller import task_router
from Controller.ws_controller import ws_router

app = FastAPI(title="HomeBot")
app.include_router(health_router)
app.include_router(ws_router)
app.include_router(send_router)
app.include_router(results_router)
app.include_router(task_router)
app.include_router(agent_router)


if __name__ == "__main__":
    from pathlib import Path

    import uvicorn

    SERVER_DIR = str(Path(__file__).resolve().parent)

    uvicorn.run(
        "App:app",
        host="0.0.0.0",
        port=8000,
        reload=True,
        app_dir=SERVER_DIR,
        reload_dirs=[SERVER_DIR],
    )
