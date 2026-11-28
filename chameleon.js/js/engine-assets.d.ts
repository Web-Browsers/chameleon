declare module '*?source' {
  const src: string;
  export default src;
}

declare module '*?inline' {
  const uri: string;
  export default uri;
}

declare module '*.json' {
  const value: { dataCompressed: boolean; dataSize: number; wasmCompressed: boolean; wasmSize: number };
  export default value;
}
