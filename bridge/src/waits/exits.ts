import type { NativePlatform } from "../platform.js";

export interface GameExit {
  pid: number;
  exitCode: number | null;
}

// Subscribes at construction so an exit before any wait is still seen.
export class ExitTracker {
  readonly gameExited: Promise<GameExit>;
  readonly shimExited: Promise<void>;
  private resolveGameExited!: (exit: GameExit) => void;
  private rejectGameExited!: (error: Error) => void;
  private markShimExited!: () => void;
  private rejectShimExited!: (error: Error) => void;
  private exit: GameExit | undefined;
  private readonly listeners = new Set<(exit: GameExit) => void>();
  private readonly unsubscribe: () => void;

  constructor(
    private readonly platform: Pick<NativePlatform, "onEvent" | "status">,
    private readonly process: { pid: number },
  ) {
    this.gameExited = new Promise((resolve, reject) => {
      this.resolveGameExited = resolve;
      this.rejectGameExited = reject;
    });
    this.shimExited = new Promise((resolve, reject) => {
      this.markShimExited = resolve;
      this.rejectShimExited = reject;
    });
    // dispose() rejects these even when no stop awaits them.
    this.gameExited.catch(() => undefined);
    this.shimExited.catch(() => undefined);
    this.unsubscribe = platform.onEvent((event) => {
      if (event.event === "gameExited" && event.pid === process.pid) {
        this.markGameExited({ pid: event.pid, exitCode: event.exitCode });
      } else if (event.event === "shimExited") {
        this.markShimExited();
      }
    });
  }

  onGameExit(listener: (exit: GameExit) => void): () => void {
    const known = this.exit;
    if (known) {
      queueMicrotask(() => {
        listener(known);
      });
      return () => undefined;
    }
    this.listeners.add(listener);
    return () => this.listeners.delete(listener);
  }

  // Catches an exit that beat the subscription.
  async confirm(): Promise<void> {
    const status = await this.platform.status();
    if (!status.running) this.markGameExited({ pid: this.process.pid, exitCode: null });
  }

  async confirmShim(): Promise<void> {
    const status = await this.platform.status();
    if (!status.owned || status.shimRunning === false) this.markShimExited();
  }

  // No event reaches a disposed tracker, so its pending waits end here.
  dispose(reason = "exit tracking ended"): void {
    this.unsubscribe();
    this.listeners.clear();
    const error = new Error(reason);
    this.rejectGameExited(error);
    this.rejectShimExited(error);
  }

  private markGameExited(exit: GameExit): void {
    if (this.exit) return;
    this.exit = exit;
    this.resolveGameExited(exit);
    for (const listener of this.listeners) listener(exit);
  }
}
