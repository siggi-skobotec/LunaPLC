// SPDX-License-Identifier: Apache-2.0
// Shared UI state for all pages, including shadow roots; not authorization.
let enabled=false;
const listeners=new Set();
export const isExpert=()=>enabled;
export function setExpert(value){
 const next=!!value;if(next===enabled)return;
 enabled=next;for(const listener of listeners)listener(enabled);
}
export function onExpertChange(listener){
 listeners.add(listener);listener(enabled);
 return()=>listeners.delete(listener);
}
