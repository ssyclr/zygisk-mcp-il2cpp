/** Globals supplied to a WebUI page worker by ZMod. */
declare const ZMod: {
  readonly config: Readonly<Record<string, unknown>>;
  /** Text assets are UTF-8 strings. Images and fonts are base64 strings. */
  readonly resources: Readonly<Record<string, string>>;
  /** Replace the text of every matching data-slot node. */
  text(slot: string, value: unknown): void;
  /** Clicks and committed input changes are routed by data-action. */
  on(action: string, callback: (value: string | boolean) => void | Promise<void>): void;
  /** Calls must be declared in this page's calls array and explicitly web-visible. */
  call<T = unknown>(api: string, args?: Record<string,unknown>): Promise<T>;
};
