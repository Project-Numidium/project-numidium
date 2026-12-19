import { Routes } from '@angular/router';

const referencePage = () => import('./pages/reference-page/reference-page').then(m => m.ReferencePage);

export const routes: Routes = [
  { path: '', pathMatch: 'full', redirectTo: 'reference/globals/Numidium' },
  { path: 'reference/:category/:name', loadComponent: referencePage },
  { path: '**', loadComponent: referencePage },
];
